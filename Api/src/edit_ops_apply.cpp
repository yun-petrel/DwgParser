#include "dwg/api/edit_ops_apply.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <span>
#include <system_error>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/compression/crc.hpp"
#include "dwg/core/diagnostics.hpp"
#include "dwg/core/document.hpp"
#include "dwg/core/format/class_table.hpp"
#include "dwg/core/format/container_r2000.hpp"
#include "dwg/core/format/container_r2004.hpp"
#include "dwg/core/format/container_r2007.hpp"
#include "dwg/core/format/r2000_stream_rebuild.hpp"
#include "dwg/core/format/r2004_writer.hpp"
#include "dwg/core/format/r2007_writer.hpp"
#include "dwg/core/model/entities/mtext.hpp"
#include "dwg/core/model/entities/object_records.hpp"
#include "dwg/core/model/entities/symbol_tables.hpp"
#include "dwg/core/model/entities/table.hpp"
#include "dwg/core/model/entities/text.hpp"
#include "dwg/core/objects/edit_ops.hpp"
#include "dwg/core/objects/entity_layer_edit.hpp"
#include "dwg/core/objects/entity_frame_reencoder.hpp"
#include "dwg/core/objects/handle_map.hpp"
#include "dwg/core/objects/layout_ops.hpp"
#include "dwg/core/objects/object_rescan.hpp"
#include "dwg/core/objects/object_stream_edit.hpp"
#include "dwg/core/objects/object_walker.hpp"
#include "dwg/core/version.hpp"
#include "edit_ops_apply_internal.hpp"
#include "database_projection.hpp"
#include "edit_ops_guards.hpp"
#include "edit_ops_layout.hpp"
#include "edit_ops_layers_internal.hpp"
#include "edit_ops_table_clone.hpp"
#include "edit_ops_table_column_insert.hpp"
#include "edit_ops_table_plans.hpp"
#include "edit_ops_table_row_insert.hpp"
#include "edit_ops_table_block_shrink.hpp"
#include "edit_ops_table_row_shrink.hpp"
#include "edit_ops_transplant.hpp"
#include "write_export_internal.hpp"

namespace dwg::api {
namespace {

namespace core = dwg::core;

}

EditOpsResult ApplyEditOpsFile(const std::string& source_path, const std::string& out_path,
                               const std::vector<EditOp>& ops) {
    EditOpsResult result;
    result.ops_total = static_cast<int>(ops.size());
    const auto fail = [&result](std::string reason, std::string detail) {
        result.detail = std::move(detail);
        if (!result.outcomes.empty()) {
            result.rejected = static_cast<int>(std::count_if(
                result.outcomes.begin(), result.outcomes.end(),
                [](const OpOutcome& o) { return o.status == OpOutcome::Status::kRejected; }));
            return result;
        }
        OpOutcome o;
        o.op_name = "apply";
        o.status = OpOutcome::Status::kRejected;
        o.reason = std::move(reason);
        result.outcomes.push_back(std::move(o));
        result.rejected = 1;
        return result;
    };

    const auto finish_failure = [&result](std::string detail) {
        for (auto& o : result.outcomes) {
            if (o.status == OpOutcome::Status::kApplied) {
                o.status = OpOutcome::Status::kUnapplied;
                o.applied = false;
                o.handle = 0;
                o.reason = "同单内有他枚被拒，整体不落盘";
            }
        }
        result.rejected = static_cast<int>(std::count_if(
            result.outcomes.begin(), result.outcomes.end(),
            [](const OpOutcome& o) { return o.status == OpOutcome::Status::kRejected; }));
        result.detail = std::move(detail);
        return result;
    };

    if (ops.empty()) return fail("操作单为空", "操作单为空");
    bool ok = false;
    const auto source = ReadWhole(source_path, &ok);
    if (!ok || source.size() < 6) return fail("读不进源文件", "读不进源文件: " + source_path);
    const auto version = core::ParseVersionSignature(
        std::string_view(reinterpret_cast<const char*>(source.data()), 6));

    const OpFlags flags = ClassifyOps(ops, &result.outcomes);
    const bool has_value = flags.has_value;
    const bool has_structural = flags.has_structural;
    const bool any_unsupported = flags.any_unsupported;
    const bool has_layer = flags.has_layer;
    const bool has_attr = flags.has_attr;
    const bool has_transplant = flags.has_transplant;
    const bool has_table_clone = flags.has_table_clone;
    const bool has_table_shrink = flags.has_table_shrink;
    const bool has_table_row_remove = flags.has_table_row_remove;
    const bool has_table_row_insert = flags.has_table_row_insert;
    const bool has_table_col_insert = flags.has_table_col_insert;
    const bool has_view_fit = flags.has_view_fit;
    const bool has_layout_rename = flags.has_layout_rename;
    const bool has_layout_add = flags.has_layout_add;
    const bool has_layout_delete = flags.has_layout_delete;
    const bool has_rename = flags.has_rename;
    const bool has_add_layer = flags.has_add_layer;
    const bool has_delete_layer = flags.has_delete_layer;
    const bool has_delete_block = flags.has_delete_block;
    if (any_unsupported) {
        return finish_failure("操作单含未实现算子（operator not yet supported）；整单未落盘");
    }
    if (version == core::DwgVersion::kAc1015 &&
        (has_add_layer || has_delete_layer || has_delete_block)) {
        for (std::size_t i = 0; i < ops.size(); ++i) {
            const auto k = ops[i].kind;
            if (k == EditOp::Kind::kAddLayer || k == EditOp::Kind::kDeleteLayer ||
                k == EditOp::Kind::kDeleteBlock) {
                auto& o = result.outcomes[i];
                o.status = OpOutcome::Status::kRejected;
                o.applied = false;
                o.reason = "AC1015/R2000 暂不支持 " + o.op_name +
                           "（仅 AC1018 / AC1021 / R2010+ 写回）";
            }
        }
        return finish_failure("操作单含 AC1015/R2000 暂不支持的图层/块增删算子；整单未落盘");
    }
    if (has_add_layer && has_delete_layer)
        return finish_failure("addLayer 与 deleteLayer 同单须分单（LAYER_CONTROL 条目刀互斥）");
    if (has_delete_block && (has_layout_add || has_layout_delete || has_structural))
        return finish_failure("deleteBlock 与布局族/结构刀同单须分单（BLOCK_CONTROL 条目刀互斥）");
    if (version == core::DwgVersion::kAc1015 && has_attr) {
        for (std::size_t i = 0; i < ops.size(); ++i) {
            const auto k = ops[i].kind;
            if (k == EditOp::Kind::kSetColor || k == EditOp::Kind::kSetLinetype ||
                k == EditOp::Kind::kSetLineWeight || k == EditOp::Kind::kSetDimStyle ||
                k == EditOp::Kind::kSetTextStyle || k == EditOp::Kind::kSetTableStyle) {
                auto& o = result.outcomes[i];
                o.status = OpOutcome::Status::kRejected;
                o.applied = false;
                o.reason = "AC1015 暂不支持属性/样式类算子（仅 R2004+/AC1021 写回）";
            }
        }
        return finish_failure("操作单含 AC1015 暂不支持的属性/样式类算子；整单未落盘");
    }
    if (const char* r2000_gate = R2000StructuralGate(
            version, has_transplant, has_table_shrink, has_table_row_remove,
            has_table_row_insert, has_table_col_insert, has_layout_add, has_layout_delete)) {
        return finish_failure(r2000_gate);
    }
    std::string clone_reject_why;
    if (edit_ops_detail::RejectR2000TableCloneIfNeeded(
            has_table_clone, version, ops, &result.outcomes, &clone_reject_why)) {
        return finish_failure(clone_reject_why);
    }
    if (const char* layout_gate =
            LayoutFamilyVersionGate(version, has_view_fit, has_layout_rename)) {
        return finish_failure(layout_gate);
    }

    if (version == core::DwgVersion::kAc1015) {
        if (has_view_fit && (has_structural || has_layout_rename ||
                             has_layout_add || has_layout_delete)) {
            return finish_failure("R2000 fitView 与其他刀同单暂不支持（须分单）");
        }
        if (has_view_fit && has_layer && !has_value) {

            std::string mix_why;
            ApplyR2000FitLayerMix(source_path, out_path, source, ops, result, &mix_why);
            if (!mix_why.empty()) return finish_failure(mix_why);
            return result;
        }
        if (has_view_fit && has_value) {

            std::string mix_why;
            ApplyR2000FitValueMix(source_path, out_path, source, ops, version, result,
                                  &mix_why);
            if (!mix_why.empty()) return finish_failure(mix_why);
            return result;
        }

        if (has_rename && !has_value && !has_structural && !has_layer && !has_transplant &&
            !has_table_shrink) {
            std::string rwhy;
            const bool handled = ApplyR2000RenameOps(source_path, out_path, ops, &result, &rwhy);
            if (!rwhy.empty()) return finish_failure(rwhy);
            if (handled) return result;
        }
        std::string fit_why;
        if (ApplyR2000ViewFitIfNeeded(source_path, out_path, source, ops, &result,
                                      &fit_why)) {
            if (!fit_why.empty()) return finish_failure(fit_why);
            return result;
        }
        if (has_value && has_structural) {
            return finish_failure("R2000 值级刀与结构刀同单暂不支持（须分单）");
        }
        if (has_table_shrink) {

            if (has_value || has_structural || has_layer || has_transplant ||
                has_table_clone || has_table_row_remove || has_table_row_insert ||
                has_table_col_insert || has_layout_rename || has_layout_add ||
                has_layout_delete) {
                return finish_failure(
                    "R2000 setTableRowCount 与其他刀同单暂不支持（须分单）");
            }
            std::string shrink_why;
            ApplyR2000TableShrink(source_path, out_path, ops, result, &shrink_why);
            if (!shrink_why.empty()) return finish_failure(shrink_why);
            return result;
        }
        if (has_structural) {
            return ApplyEditOpsR2000(source_path, out_path, ops);
        }

    } else if (version != core::DwgVersion::kAc1021 && !core::IsR2004Plus(version)) {
        return fail("版本道不支持",
                    std::string("操作单写出支持 AC1015/R2000、R2004 家族与 AC1021，本文件是 ") +
                        std::string(core::VersionSignature(version)));
    }

    core::objects::GeometryEditMap edit_map;

    std::map<std::uint64_t, double> dimstyle_scale;
    std::map<std::uint64_t, std::vector<std::size_t>> value_op_indices;
    std::set<std::uint64_t> transform_handles;
    const auto reject_at = [&](std::size_t i, std::uint64_t handle, std::string reason) {
        auto& o = result.outcomes[i];
        o.status = OpOutcome::Status::kRejected;
        o.applied = false;
        o.handle = handle;
        o.reason = std::move(reason);
    };
    if (has_value) {
        const std::string register_why = RegisterValueOps(
            ops, &result.outcomes, version, &edit_map, &value_op_indices,
            &transform_handles, &dimstyle_scale);
        if (!register_why.empty()) return finish_failure(register_why);
    }
    std::map<std::uint64_t, std::size_t> value_index;
    for (const auto& [handle, indices] : value_op_indices) {
        if (!indices.empty()) value_index.emplace(handle, indices.front());
    }

    if (version == core::DwgVersion::kAc1015) {
        std::string r2000_why;
        if (ApplyR2000ValueOps(source_path, out_path, ops, version, edit_map,
                               value_op_indices, result, &r2000_why)) {
            if (!r2000_why.empty()) return finish_failure(r2000_why);
            return result;
        }
    }

    core::Diagnostics diags;
    std::vector<std::uint8_t> objects;
    std::vector<std::uint8_t> handles;
    if (version == core::DwgVersion::kAc1021) {
        auto c = core::format::ContainerR2007::TryParse(source, diags);
        if (!c) return finish_failure("R2007 容器解析失败\n" + diags.ToText());
        auto o = c->ReadSection(source, "AcDb:AcDbObjects", diags);
        auto h = c->ReadSection(source, "AcDb:Handles", diags);
        if (!o || !h) return finish_failure("AcDb:AcDbObjects / AcDb:Handles 节取不出");
        objects = std::move(o->MutableData());
        handles = std::move(h->MutableData());
    } else {
        auto c = core::format::ContainerR2004::TryParse(source, version, diags);
        if (!c) return finish_failure("R2004 容器解析失败\n" + diags.ToText());
        const core::format::Section* o = c->FindSection("AcDb:AcDbObjects");
        const core::format::Section* h = c->FindSection("AcDb:Handles");
        if (o == nullptr || h == nullptr) {
            return finish_failure("AcDb:AcDbObjects / AcDb:Handles 节取不出");
        }
        objects = o->Data();
        handles = h->Data();
    }

    const auto map_raw = core::objects::ParseHandleOffsets(handles, diags);
    std::vector<std::pair<std::uint64_t, std::uint32_t>> map_pairs;
    std::set<std::uint32_t> seen;
    for (const auto& m : map_raw) {
        if (m.offset != 0 && static_cast<std::uint64_t>(m.offset) + 2 < objects.size()) {
            map_pairs.emplace_back(m.handle, m.offset);
            seen.insert(m.offset);
        }
    }
    const auto rescan = core::objects::RescanUnmappedObjects(objects, version, seen, diags);
    for (const auto& f : rescan.frames) map_pairs.emplace_back(f.Handle(), f.MsStart());

    const auto classes = ParseClassesForEdits(source, version, diags);

    core::Diagnostics walk_diags;
    auto walk = core::objects::WalkObjects(objects, map_pairs, version, walk_diags);
    if (walk.frames.empty()) return finish_failure("对象流无可定位帧");

    std::map<std::uint64_t, std::size_t> frame_by_handle;
    std::uint64_t max_handle = 0;
    for (std::size_t i = 0; i < walk.frames.size(); ++i) {
        frame_by_handle.emplace(walk.frames[i].Handle(), i);
        if (walk.frames[i].Handle() > max_handle) max_handle = walk.frames[i].Handle();
    }

    core::objects::FrameContext ctx;
    std::map<std::string, std::uint64_t> layer_by_name;
    std::set<std::uint64_t> layer_record_handles;
    BlockHeaderIndex block_index;
    std::uint64_t block_control_handle = 0;
    core::Document host_doc = core::Document::LoadFromBytes(source_path, source);
    std::set<std::uint64_t> style_record_handles;

    std::map<std::string, std::uint64_t> ltype_by_name;
    std::map<std::string, std::uint64_t> style_by_name;
    std::map<std::string, std::uint64_t> dimstyle_by_name;
    std::map<std::string, std::uint64_t> tablestyle_by_name;
    {
        core::Document& doc = host_doc;

        ResolveDonorContext(doc, &ctx, &layer_by_name, &layer_record_handles,
                            &block_control_handle, &block_index);
        for (const auto& t : doc.TableObjects()) {
            if (dynamic_cast<const core::StyleRecordObject*>(t.get()) != nullptr) {
                style_record_handles.insert(t->HandleId());
            }
            if (const auto* lt = dynamic_cast<const core::LtypeRecordObject*>(t.get())) {
                if (!lt->Name().empty()) ltype_by_name.emplace(lt->Name(), lt->HandleId());
            } else if (const auto* st = dynamic_cast<const core::StyleRecordObject*>(t.get())) {
                if (!st->Name().empty()) style_by_name.emplace(st->Name(), st->HandleId());
            } else if (const auto* ds = dynamic_cast<const core::DimStyleRecordObject*>(t.get())) {
                if (!ds->Data().name.empty())
                    dimstyle_by_name.emplace(ds->Data().name, ds->HandleId());
            }
        }
        {

            const CompanionStyleNames names = CollectCompanionStyleNames(doc.CompanionObjects());
            for (const auto& [h, nm] : names.table_styles) {
                if (!nm.empty()) tablestyle_by_name.emplace(nm, h);
            }
        }

        for (std::size_t i = 0; i < ops.size(); ++i) {
            if (ops[i].kind != EditOp::Kind::kSetTableCell) continue;
            const auto why = TableCellRejectReason(doc, ops[i]);
            if (!why.empty()) reject_at(i, ops[i].target, why);
        }
    }

    std::map<std::uint64_t, std::vector<std::uint8_t>> value_frames;
    std::vector<ValueShift> value_shifts;
    std::set<std::uint64_t> pending_delete;
    std::set<std::uint64_t> used_new_handles;
    std::vector<core::objects::EditOpsReport::Added> added;

    std::vector<std::uint64_t> ms_added;

    std::set<std::uint64_t> block_frame_handles;
    std::map<std::uint64_t, std::vector<std::uint64_t>> block_control_entries;
    std::vector<std::pair<std::uint64_t, std::vector<std::uint8_t>>> block_control_patches;
    std::set<std::string> block_def_names;
    for (std::size_t i = 0; i < ops.size(); ++i) {
        const auto& op = ops[i];
        core::objects::EditOp core_op = ToCore(op);
        OpOutcome o;
        o.index = i;
        o.op_name = core::objects::EditOpName(core_op.kind);
        o.status = OpOutcome::Status::kApplied;
        o.applied = true;
        if (core_op.kind == core::objects::EditOp::Kind::kDelete) {
            if (frame_by_handle.find(op.target) == frame_by_handle.end()) {
                o.status = OpOutcome::Status::kRejected;
                o.applied = false;
                o.reason = "句柄 0x" + Hex64(op.target) + " 不在本图对象流";
            } else if (pending_delete.count(op.target) != 0) {
                o.status = OpOutcome::Status::kRejected;
                o.applied = false;
                o.reason = "句柄在本单内被重复删除";
            } else if (value_op_indices.count(op.target) != 0) {

                o.status = OpOutcome::Status::kRejected;
                o.applied = false;
                o.reason = "delete 与同柄值级刀逐帧互斥（须分单）";
            } else {
                pending_delete.insert(op.target);
                o.handle = op.target;
            }
            result.outcomes[i] = std::move(o);
            continue;
        }
        if (core_op.kind == core::objects::EditOp::Kind::kSetText ||
            core_op.kind == core::objects::EditOp::Kind::kSetAttrib ||
            core_op.kind == core::objects::EditOp::Kind::kTransformEntity ||
            core_op.kind == core::objects::EditOp::Kind::kSetTableCell) {

            if (frame_by_handle.find(op.target) == frame_by_handle.end()) {
                o.status = OpOutcome::Status::kRejected;
                o.applied = false;
                o.reason = "句柄 0x" + Hex64(op.target) + " 不在本图对象流";
            } else if (pending_delete.count(op.target) != 0) {
                o.status = OpOutcome::Status::kRejected;
                o.applied = false;
                o.reason = "delete 与同柄值级刀逐帧互斥（须分单）";
            }
            result.outcomes[i] = std::move(o);
            continue;
        }
        if (core_op.kind == core::objects::EditOp::Kind::kSetColor ||
            core_op.kind == core::objects::EditOp::Kind::kSetLinetype ||
            core_op.kind == core::objects::EditOp::Kind::kSetLineWeight ||
            core_op.kind == core::objects::EditOp::Kind::kSetDimStyle ||
            core_op.kind == core::objects::EditOp::Kind::kSetTextStyle ||
            core_op.kind == core::objects::EditOp::Kind::kSetTableStyle) {

            if (frame_by_handle.find(op.target) == frame_by_handle.end()) {
                o.status = OpOutcome::Status::kRejected;
                o.applied = false;
                o.reason = "句柄 0x" + Hex64(op.target) + " 不在本图对象流";
            } else if (pending_delete.count(op.target) != 0) {
                o.status = OpOutcome::Status::kRejected;
                o.applied = false;
                o.reason = "delete 与同柄属性/样式刀逐帧互斥（须分单）";
            }
            result.outcomes[i] = std::move(o);
            continue;
        }
        if (core_op.kind == core::objects::EditOp::Kind::kSetLayer ||
            core_op.kind == core::objects::EditOp::Kind::kSetLayerFlags ||
            core_op.kind == core::objects::EditOp::Kind::kSetLayerColor ||
            core_op.kind == core::objects::EditOp::Kind::kSetLayerLinetype) {

            if (op.target != 0) {
                if (frame_by_handle.find(op.target) == frame_by_handle.end()) {
                    o.status = OpOutcome::Status::kRejected;
                    o.applied = false;
                    o.reason = "句柄 0x" + Hex64(op.target) + " 不在本图对象流";
                } else if (pending_delete.count(op.target) != 0) {
                    o.status = OpOutcome::Status::kRejected;
                    o.applied = false;
                    o.reason = "delete 与同柄层刀逐帧互斥（须分单）";
                }
            }
            result.outcomes[i] = std::move(o);
            continue;
        }
        if (core_op.kind == core::objects::EditOp::Kind::kTransplantTable) {

            result.outcomes[i] = std::move(o);
            continue;
        }
        if (core_op.kind == core::objects::EditOp::Kind::kAddTableClone) {

            result.outcomes[i] = std::move(o);
            continue;
        }
        if (core_op.kind == core::objects::EditOp::Kind::kSetTableRowCount ||
            core_op.kind == core::objects::EditOp::Kind::kRemoveTableRowsAt ||
            core_op.kind == core::objects::EditOp::Kind::kAddTableEmptyRows ||
            core_op.kind == core::objects::EditOp::Kind::kAddTableEmptyColumns) {

            result.outcomes[i] = std::move(o);
            continue;
        }
        if (core_op.kind == core::objects::EditOp::Kind::kFitView ||
            core_op.kind == core::objects::EditOp::Kind::kRenameLayout ||
            core_op.kind == core::objects::EditOp::Kind::kAddLayout ||
            core_op.kind == core::objects::EditOp::Kind::kDeleteLayout ||
            core_op.kind == core::objects::EditOp::Kind::kRenameLayer ||
            core_op.kind == core::objects::EditOp::Kind::kRenameTextStyle ||
            core_op.kind == core::objects::EditOp::Kind::kRenameDimStyle ||
            core_op.kind == core::objects::EditOp::Kind::kRenameTableStyle ||
            core_op.kind == core::objects::EditOp::Kind::kRenameBlock ||
            core_op.kind == core::objects::EditOp::Kind::kRenameLinetype ||
            core_op.kind == core::objects::EditOp::Kind::kAddLayer ||
            core_op.kind == core::objects::EditOp::Kind::kDeleteLayer ||
            core_op.kind == core::objects::EditOp::Kind::kDeleteBlock) {

            result.outcomes[i] = std::move(o);
            continue;
        }
        if (core_op.kind == core::objects::EditOp::Kind::kAddBlockReference) {

            const std::string blk_why = ResolveBlockHeader(block_index, &core_op);
            if (!blk_why.empty()) {
                o.status = OpOutcome::Status::kRejected;
                o.applied = false;
                o.reason = blk_why;
                result.outcomes[i] = std::move(o);
                continue;
            }
            if (!core_op.attribs.empty()) {

                if (!core_op.linetype_name.empty() || core_op.line_weight_raw >= 0) {
                    o.status = OpOutcome::Status::kRejected;
                    o.applied = false;
                    o.reason = "addBlockReference 带 attributes 时 linetype/lineweight 暂不接入"
                               "（属性链不在本阶段射程；请去掉 attributes 或两键）";
                    result.outcomes[i] = std::move(o);
                    continue;
                }
                core::objects::FrameContext attr_ctx = ctx;
                if (!core_op.layer_name.empty()) {
                    const auto lit = layer_by_name.find(core_op.layer_name);
                    if (lit == layer_by_name.end()) {
                        o.status = OpOutcome::Status::kRejected;
                        o.applied = false;
                        o.reason = "图层名「" + core_op.layer_name + "」不在本图 LAYER 表";
                        result.outcomes[i] = std::move(o);
                        continue;
                    }
                    attr_ctx.layer_handle = lit->second;
                }
                if (core_op.color != 0) attr_ctx.color = static_cast<std::uint16_t>(core_op.color);
                std::string attr_why;
                BlockAttribApplyOutcome attr;
                attr_why = ApplyBlockReferenceAttribs(version, core_op, attr_ctx, max_handle,
                                                      used_new_handles, &attr);
                if (!attr_why.empty()) {
                    reject_at(i, 0, attr_why);
                } else {
                    for (auto& a : attr.added) {
                        used_new_handles.insert(a.handle);
                        added.push_back(std::move(a));
                    }
                    max_handle = attr.max_handle;
                    o.handle = attr.insert_handle;
                    ms_added.push_back(attr.insert_handle);
                    result.outcomes[i] = std::move(o);
                }
                continue;
            }
        }
        if (core_op.kind == core::objects::EditOp::Kind::kAddBlockDefinition) {

            if (!core_op.linetype_name.empty() || core_op.line_weight_raw >= 0) {
                o.status = OpOutcome::Status::kRejected;
                o.applied = false;
                o.reason = "addBlockDefinition 的 linetype/lineweight 暂不接入"
                           "（块定义与 members 不在本阶段射程）";
                result.outcomes[i] = std::move(o);
                continue;
            }
            core::objects::FrameContext def_ctx = ctx;
            if (!core_op.layer_name.empty()) {
                const auto lit = layer_by_name.find(core_op.layer_name);
                if (lit == layer_by_name.end()) {
                    o.status = OpOutcome::Status::kRejected;
                    o.applied = false;
                    o.reason = "图层名「" + core_op.layer_name + "」不在本图 LAYER 表";
                    result.outcomes[i] = std::move(o);
                    continue;
                }
                def_ctx.layer_handle = lit->second;
            }
            if (core_op.color != 0) def_ctx.color = static_cast<std::uint16_t>(core_op.color);
            BlockDefApplyOutcome blk;
            const std::string blk_why = ApplyBlockDefinitionOp(
                core_op, version, walk.frames, block_index, block_def_names,
                def_ctx, max_handle, used_new_handles, &blk);
            if (!blk_why.empty()) {
                o.status = OpOutcome::Status::kRejected;
                o.applied = false;
                o.reason = blk_why;
                result.outcomes[i] = std::move(o);
                continue;
            }
            for (auto& a : blk.added) {
                used_new_handles.insert(a.handle);
                added.push_back(std::move(a));
            }
            max_handle = blk.max_handle;

            block_control_entries[blk.control_handle].push_back(blk.control_entry);

            block_index.handles.insert(blk.block_header_handle);
            block_index.by_name.emplace(core_op.block_name, blk.block_header_handle);
            block_def_names.insert([](std::string s) {
                for (char& c : s) {
                    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
                }
                return s;
            }(core_op.block_name));
            o.handle = blk.block_header_handle;
            result.outcomes[i] = std::move(o);
            continue;
        }

        std::uint64_t handle = op.at_handle;
        if (handle == 0) handle = max_handle + 1;
        if (handle <= max_handle || frame_by_handle.count(handle) != 0 ||
            used_new_handles.count(handle) != 0) {
            o.status = OpOutcome::Status::kRejected;
            o.applied = false;
            o.reason = "落点句柄须为本图最大句柄之上的新句柄（尾接）";
            result.outcomes[i] = std::move(o);
            continue;
        }

        std::int16_t type_code = TypeCodeOf(op.kind);
        if (core_op.kind == core::objects::EditOp::Kind::kAddDimension) {
            type_code = core::objects::DimensionTypeCode(core_op.dim_kind);
            if (type_code == 0) {
                o.status = OpOutcome::Status::kRejected;
                o.applied = false;
                o.reason = "射程外：addDimension.kind=「" + core_op.dim_kind +
                           "」不合法（linear/aligned/angular/radius/diameter）";
                result.outcomes[i] = std::move(o);
                continue;
            }
        }
        core::objects::FrameContext frame_ctx = ctx;

        if (core_op.kind == core::objects::EditOp::Kind::kAddText ||
            core_op.kind == core::objects::EditOp::Kind::kAddMText) {
            if (op.block_header_handle != 0) {
                if (style_record_handles.count(op.block_header_handle) == 0) {
                    o.status = OpOutcome::Status::kRejected;
                    o.applied = false;
                    o.reason = "文字样式句柄 0x" + Hex64(op.block_header_handle) +
                               " 不在本图 STYLE 表";
                    result.outcomes[i] = std::move(o);
                    continue;
                }
                frame_ctx.style_handle = op.block_header_handle;
            }
        }
        if (!core_op.layer_name.empty()) {
            const auto lit = layer_by_name.find(core_op.layer_name);
            if (lit == layer_by_name.end()) {
                o.status = OpOutcome::Status::kRejected;
                o.applied = false;
                o.reason = "图层名「" + core_op.layer_name + "」不在本图 LAYER 表";
                result.outcomes[i] = std::move(o);
                continue;
            }
            frame_ctx.layer_handle = lit->second;
        }
        if (core_op.color != 0) frame_ctx.color = static_cast<std::uint16_t>(core_op.color);

        {
            const std::string attr_why =
                ResolveAddEntityAttrs(core_op, ltype_by_name, &frame_ctx);
            if (!attr_why.empty()) {
                o.status = OpOutcome::Status::kRejected;
                o.applied = false;
                o.reason = attr_why;
                result.outcomes[i] = std::move(o);
                continue;
            }
        }
        std::string why;
        auto frame = core::objects::BuildEntityFrame(version, handle, type_code,
                                                     core_op, frame_ctx, &why);
        if (!frame) {
            o.status = OpOutcome::Status::kRejected;
            o.applied = false;
            o.reason = why.empty() ? "帧发射失败" : why;
            result.outcomes[i] = std::move(o);
            continue;
        }
        used_new_handles.insert(handle);
        max_handle = handle;
        o.handle = handle;
        added.push_back({handle, type_code, std::move(*frame)});
        ms_added.push_back(handle);

        if (!core_op.dim_block_items.empty()) {
            std::string block_why;
            const DimHostAnchors anchors{ctx.acad_appid_handle, block_control_handle};
            TryEmitDimensionBlock(version, core_op, type_code, handle, frame_ctx, anchors,
                                  objects, walk.frames, &max_handle, &used_new_handles,
                                  &added, &block_frame_handles, &block_control_entries,
                                  &block_why);
        }
        result.outcomes[i] = std::move(o);
    }

    std::set<std::uint64_t> added_layer_handles;
    if (has_add_layer) {
        const std::string add_why = PlanLayerAdditions(
            host_doc, objects, walk.frames, frame_by_handle, version, ops, ltype_by_name,
            &result.outcomes, &value_frames, &value_shifts, &added, &used_new_handles,
            &max_handle, &layer_by_name, &layer_record_handles, &added_layer_handles);
        if (!add_why.empty()) return finish_failure(add_why);
    }
    if (has_delete_layer || has_delete_block) {
        const std::string del_why = PlanSymbolDeletions(
            host_doc, objects, walk.frames, frame_by_handle, version, ops, &result.outcomes,
            &pending_delete, &value_frames, &value_shifts, &layer_by_name,
            &layer_record_handles);
        if (!del_why.empty()) return finish_failure(del_why);
    }

    edit_ops_detail::LayerEditPlan layer_plan;
    {
        edit_ops_detail::LayerPlanContext lctx;
        lctx.ops = &ops;
        lctx.frame_by_handle = &frame_by_handle;
        lctx.pending_delete = &pending_delete;
        lctx.value_op_indices = &value_op_indices;
        lctx.transform_handles = &transform_handles;
        lctx.layer_by_name = &layer_by_name;
        lctx.layer_record_handles = &layer_record_handles;
        lctx.ltype_by_name = &ltype_by_name;
        edit_ops_detail::PlanLayerEdits(lctx, &result, &layer_plan);
    }

    if (!added_layer_handles.empty() && !layer_plan.layer_record_ops.empty()) {
        const std::string patch_why = ApplyAddLayerRecordPatches(
            layer_plan.layer_record_ops, layer_plan.layer_record_op_indices, version,
            added_layer_handles, &added, &result.outcomes);
        if (!patch_why.empty()) return finish_failure(patch_why);
    }
    const auto& layer_edits = layer_plan.layer_edits;
    const auto& layer_op_indices = layer_plan.layer_op_indices;
    const auto& layer_record_ops = layer_plan.layer_record_ops;
    const auto& layer_record_op_indices = layer_plan.layer_record_op_indices;
    const auto& layer_flag_edits = layer_plan.layer_flag_edits;
    const auto& layer_flag_op_indices = layer_plan.layer_flag_op_indices;

    std::map<std::uint64_t, std::vector<EntityAttrPlanOp>> attr_plan;
    std::map<std::uint64_t, std::vector<std::size_t>> attr_plan_indices;
    if (has_attr) {
        std::set<std::uint64_t> layer_entity_handles;
        for (const auto& [h, target] : layer_edits) {
            (void)target;
            layer_entity_handles.insert(h);
        }
        EntityAttrPlanContext actx;
        actx.ops = &ops;
        actx.frame_by_handle = &frame_by_handle;
        actx.pending_delete = &pending_delete;
        actx.layer_entity_handles = &layer_entity_handles;
        actx.doc = &host_doc;
        actx.ltype_by_name = &ltype_by_name;
        actx.style_by_name = &style_by_name;
        actx.dimstyle_by_name = &dimstyle_by_name;
        actx.tablestyle_by_name = &tablestyle_by_name;
        PlanEntityAttrOps(actx, &result, &attr_plan, &attr_plan_indices);
    }

    std::map<std::uint64_t, std::vector<std::uint8_t>> transplant_frames;
    edit_ops_detail::TransplantPlan transplant_plan;
    if (has_transplant) {
        std::set<std::uint64_t> layer_handles;
        for (const auto& [h, ed] : layer_edits) layer_handles.insert(h);
        for (const auto& [h, ed] : layer_record_ops) layer_handles.insert(h);
        for (const auto& [h, ed] : layer_flag_edits) layer_handles.insert(h);
        std::set<std::uint64_t> value_handles;
        for (const auto& [h, idx] : value_index) value_handles.insert(h);
        const std::string tp_why = edit_ops_detail::PlanTransplants(
            host_doc, objects, walk.frames, version, ops, value_handles, pending_delete,
            layer_handles, max_handle, block_control_handle, &result.outcomes,
            &transplant_frames, &transplant_plan);
        if (!tp_why.empty()) return finish_failure(tp_why);

        for (const auto& dh : transplant_plan.demolish_handles) pending_delete.insert(dh);
    }

    edit_ops_detail::TableKnifePlans knife;
    {
        edit_ops_detail::TableKnifePlanContext kctx;
        kctx.host_doc = &host_doc;
        kctx.objects = &objects;
        kctx.frames = &walk.frames;
        kctx.version = version;
        kctx.ops = &ops;
        kctx.layer_edits = &layer_edits;
        kctx.layer_flag_edits = &layer_flag_edits;
        kctx.value_index = &value_index;
        kctx.pending_delete = &pending_delete;
        kctx.transplant = &transplant_plan;
        kctx.outcomes = &result.outcomes;
        kctx.added = &added;
        kctx.control_patches = &block_control_patches;
        kctx.used_new_handles = &used_new_handles;
        kctx.max_handle = &max_handle;
        kctx.has_table_clone = has_table_clone;
        kctx.has_table_shrink = has_table_shrink;
        kctx.has_table_row_remove = has_table_row_remove;
        kctx.has_table_row_insert = has_table_row_insert;
        kctx.has_table_col_insert = has_table_col_insert;
        const std::string table_why = edit_ops_detail::PlanTableKnifeFamilies(kctx, &knife);
        if (!table_why.empty()) return finish_failure(table_why);
    }

    std::map<std::uint64_t, std::vector<std::uint8_t>> rename_frames;
    std::map<std::uint64_t, std::vector<std::uint8_t>> symbol_rename_frames;
    if (has_layout_rename) {
        const std::string rename_why = PlanLayoutRenames(host_doc, objects, walk.frames, ops,
                                                          &result.outcomes, &rename_frames);
        if (!rename_why.empty()) return finish_failure(rename_why);
    }

    if (has_rename) {
        const std::string rename_why =
            PlanSymbolRenames(host_doc, objects, walk.frames, frame_by_handle, version,
                              host_doc.Codepage(), ops, &result.outcomes,
                              &symbol_rename_frames);
        if (!rename_why.empty()) return finish_failure(rename_why);
    }

    LayoutFamilyPlan layout_plan;
    if (has_layout_add || has_layout_delete) {
        if (!block_control_patches.empty() || !block_control_entries.empty()) {
            return finish_failure(
                "BLOCK_CONTROL 条目向量同单多刀（布局族与块定义/标注块）暂不支持（须分单）");
        }
        const std::string layout_why = ApplyLayoutFamilyAddsDeletes(
            host_doc, objects, walk.frames, ops, version, ctx, &result.outcomes,
            &layout_plan, &added, &pending_delete, &block_frame_handles,
            &block_control_patches, &used_new_handles, &max_handle);
        if (!layout_why.empty()) return finish_failure(layout_why);
    }

    for (const auto& o : result.outcomes) {
        if (o.status == OpOutcome::Status::kApplied) continue;
        for (auto& r : result.outcomes) {
            if (r.status == OpOutcome::Status::kApplied) {
                r.status = OpOutcome::Status::kUnapplied;
                r.applied = false;
                r.handle = 0;
                r.reason = "同单内有他枚被拒，整体不落盘";
            }
        }
        result.detail = "操作单被拒（第 " + std::to_string(o.index + 1) + " 枚 " +
                        o.op_name + "：" + o.reason + "）；整单未落盘";
        result.rejected = static_cast<int>(std::count_if(
            result.outcomes.begin(), result.outcomes.end(),
            [](const OpOutcome& x) { return x.status == OpOutcome::Status::kRejected; }));
        return result;
    }

    if (const std::string mirror_why = SyncTableCellMirrors(
            host_doc, version, ops, result.outcomes, objects, frame_by_handle,
            walk.frames, &edit_map, &max_handle, &used_new_handles, &added,
            &value_frames, &value_shifts);
        !mirror_why.empty()) {
        return finish_failure(mirror_why);
    }

    if (has_table_shrink && !knife.shrink_records.empty()) {
        std::set<std::uint64_t> block_drops;
        const std::string bs_why = edit_ops_detail::PlanTableRowShrinkBlockSyncs(
            host_doc, version, knife.shrink_records, frame_by_handle, walk.frames, objects,
            pending_delete, &edit_map, &value_frames, &value_shifts, &block_drops);
        if (!bs_why.empty()) return finish_failure(bs_why);
        for (const std::uint64_t h : block_drops) pending_delete.insert(h);
    }

    if (!knife.remove_records.empty() || !knife.insert_records.empty()) {
        std::vector<edit_ops_detail::TableRowBlockSyncEntry> sync_entries;
        for (const auto& r : knife.remove_records)
            sync_entries.push_back({r.table_handle, r.orig_rows, r.at, r.count, false});
        for (const auto& r : knife.insert_records)
            sync_entries.push_back({r.table_handle, r.orig_rows, r.at, r.count, true});
        std::set<std::uint64_t> block_drops;
        const std::string bs_why = edit_ops_detail::PlanTableRowBlockSyncs(
            host_doc, version, sync_entries, frame_by_handle, walk.frames, objects,
            pending_delete, &edit_map, &value_frames, &value_shifts, &block_drops,
            &added, &max_handle, &used_new_handles);
        if (!bs_why.empty()) return finish_failure(bs_why);
        for (const std::uint64_t h : block_drops) pending_delete.insert(h);
    }

    if (const std::string knife_why = ApplyValueKnifeFrames(
            walk.frames, objects, version, diags, classes, edit_map, dimstyle_scale,
            layer_edits, layer_record_ops, layer_op_indices, layer_record_op_indices,
            attr_plan, attr_plan_indices, value_op_indices, &result.outcomes, &value_frames,
            &value_shifts);
        !knife_why.empty()) {
        return finish_failure(knife_why);
    }

    if (const std::string merge_err = MergeBlockControlEntries(
            block_control_entries, objects, version, frame_by_handle, walk.frames,
            &value_frames, &value_shifts);
        !merge_err.empty()) {
        return finish_failure(merge_err);
    }
    if (const std::string merge_err = MergeBlockControlPatches(
            &block_control_patches, frame_by_handle, walk.frames, &value_frames,
            &value_shifts);
        !merge_err.empty()) {
        return finish_failure(merge_err);
    }

    if (const std::string merge_why = MergeReplacementFrames(
            transplant_frames, "transplantTable", rename_frames, "renameLayout", walk.frames,
            &value_frames, &value_shifts);
        !merge_why.empty()) {
        return finish_failure(merge_why);
    }
    if (!symbol_rename_frames.empty()) {
        const std::map<std::uint64_t, std::vector<std::uint8_t>> empty_batch;
        if (const std::string swhy = MergeReplacementFrames(
                symbol_rename_frames, "renameTableRecord", empty_batch, "", walk.frames,
                &value_frames, &value_shifts);
            !swhy.empty()) {
            return finish_failure(swhy);
        }
    }

    for (auto& [bh, bytes] : transplant_plan.block_frames) {
        added.push_back({bh, transplant_plan.added_types.at(bh), std::move(bytes)});
        used_new_handles.insert(bh);
        max_handle = std::max(max_handle, bh);
    }
    if (!transplant_plan.block_register.empty() ||
        !transplant_plan.demolish_block_headers.empty()) {
        const auto fit = frame_by_handle.find(block_control_handle);
        if (fit == frame_by_handle.end())
            return finish_failure("显示块块头登记失败：本图 BLOCK_CONTROL 句柄解不出。");
        core::objects::BlockControlEntryDelta delta;
        delta.add = transplant_plan.block_register;
        delta.remove = transplant_plan.demolish_block_headers;
        std::string reg_why;
        std::optional<std::vector<std::uint8_t>> patched;
        if (delta.remove.empty()) {

            patched = core::objects::PatchBlockControlAddEntries(
                objects, walk.frames[fit->second].MsStart(), version, delta.add, &reg_why);
        } else {
            patched = core::objects::PatchBlockControlEntries(
                objects, walk.frames[fit->second].MsStart(), version, delta, &reg_why);
        }
        if (!patched.has_value())
            return finish_failure("显示块块头登记失败：" + reg_why);
        const std::uint64_t ctrl_old_end =
            static_cast<std::uint64_t>(walk.frames[fit->second].BodyEnd()) + 2;
        value_shifts.push_back(
            {ctrl_old_end, static_cast<std::int64_t>(patched->size()) -
                               static_cast<std::int64_t>(ctrl_old_end -
                                                         walk.frames[fit->second].MsStart())});
        value_frames.emplace(block_control_handle, std::move(*patched));
    }

    if (const std::string merge_why = MergeReplacementFrames(
            knife.clone_host_frames, "addTableClone", knife.shrink_frames,
            "setTableRowCount", walk.frames, &value_frames, &value_shifts);
        !merge_why.empty()) {
        return finish_failure(merge_why);
    }

    static const std::map<std::uint64_t, std::vector<std::uint8_t>> kNoReplacementFrames;
    if (const std::string merge_why = MergeReplacementFrames(
            knife.remove_frames, "removeTableRowsAt", kNoReplacementFrames,
            "setTableRowCount", walk.frames, &value_frames, &value_shifts);
        !merge_why.empty()) {
        return finish_failure(merge_why);
    }

    if (const std::string merge_why = MergeReplacementFrames(
            knife.insert_frames, "addTableEmptyRows", kNoReplacementFrames,
            "setTableRowCount", walk.frames, &value_frames, &value_shifts);
        !merge_why.empty()) {
        return finish_failure(merge_why);
    }

    std::map<std::uint64_t, std::vector<std::uint8_t>> companion_531_frames;
    for (const auto& rec : knife.insert_records) {
        if (rec.content_handle != 0 && !rec.content_frame.empty())
            companion_531_frames.emplace(rec.content_handle, rec.content_frame);
    }
    if (!companion_531_frames.empty()) {
        if (const std::string merge_why = MergeReplacementFrames(
                companion_531_frames, "addTableEmptyRows(531 随迁)", kNoReplacementFrames,
                "setTableRowCount", walk.frames, &value_frames, &value_shifts);
            !merge_why.empty()) {
            return finish_failure(merge_why);
        }
    }

    if (const std::string merge_why = MergeReplacementFrames(
            knife.col_insert_frames, "addTableEmptyColumns", kNoReplacementFrames,
            "setTableRowCount", walk.frames, &value_frames, &value_shifts);
        !merge_why.empty()) {
        return finish_failure(merge_why);
    }

    if (!ms_added.empty() || !pending_delete.empty()) {
        const std::uint64_t ms = core::objects::ModelSpaceBlockHandle(host_doc);
        const auto ms_fit = ms != 0 ? frame_by_handle.find(ms) : frame_by_handle.end();
        if (ms_fit == frame_by_handle.end()) {
            return finish_failure("模型空间块头重指失败：*Model_Space 句柄解不出。");
        }
        if (value_frames.count(ms) != 0) {
            return finish_failure("模型空间块头同单多刀（与其他整帧替换刀撞帧）暂不支持（须分单）");
        }
        const std::vector<std::uint64_t> drop_vec(pending_delete.begin(),
                                                  pending_delete.end());
        std::string retarget_why;
        auto ms_patched = core::objects::PatchBlockHeaderRetargetOwned(
            objects, walk.frames[ms_fit->second], version, drop_vec, ms_added,
            &retarget_why);
        if (!ms_patched.has_value()) {
            return finish_failure("模型空间块头重指失败：" + retarget_why);
        }
        const std::uint64_t ms_old_end =
            static_cast<std::uint64_t>(walk.frames[ms_fit->second].BodyEnd()) + 2;
        value_shifts.push_back(
            {ms_old_end, static_cast<std::int64_t>(ms_patched->size()) -
                             static_cast<std::int64_t>(ms_old_end -
                                                       walk.frames[ms_fit->second].MsStart())});
        value_frames.emplace(ms, std::move(*ms_patched));
    }

    std::vector<std::uint8_t> buf;
    std::optional<std::vector<std::uint8_t>> built;
    {
        const GuardInput g_in = MakeGuardInput(
            source, source_path, out_path, version, objects, walk.frames, handles, &ops,
            &result.outcomes, &diags);
        const GuardPlans g_plans = MakeGuardPlans(
            &layout_plan, has_layout_add || has_layout_delete, has_view_fit,
            &transplant_plan, has_transplant, &knife.clone_plans, &knife.shrink_records,
            &knife.remove_records, &pending_delete, &value_frames, &value_shifts, &added);

        GuardProduct g_out;
        const std::string rebuild_why =
            RebuildObjectAndHandleSections(g_in, g_plans, &g_out);
        if (!rebuild_why.empty()) return finish_failure(rebuild_why);
        buf = std::move(g_out.objects);
        built = std::move(g_out.built);
    }

    {
        const GuardInput g_in = MakeGuardInput(
            source, source_path, out_path, version, objects, walk.frames, handles, &ops,
            &result.outcomes, &diags);
        const GuardPlans g_plans = MakeGuardPlans(
            &layout_plan, has_layout_add || has_layout_delete, has_view_fit,
            &transplant_plan, has_transplant, &knife.clone_plans, &knife.shrink_records,
            &knife.remove_records, &pending_delete, &value_frames, &value_shifts, &added);

        const std::string stage_why = ApplyLayoutAndViewFitStages(g_in, g_plans, &built);
        if (!stage_why.empty()) return finish_failure(stage_why);
        const std::string verify_why = VerifyProductFamilies(g_in, g_plans, *built);
        if (!verify_why.empty()) return finish_failure(verify_why);
    }

    if (!knife.insert_records.empty()) {
        auto product = core::Document::LoadFromBytes(out_path, *built);
        const std::string verify_why = edit_ops_detail::VerifyTableRowInsertProduct(
            product, *built, version, knife.insert_records);
        if (!verify_why.empty()) return finish_failure(verify_why);
    }

    if (!knife.col_insert_records.empty()) {
        auto product = core::Document::LoadFromBytes(out_path, *built);
        const std::string verify_why = edit_ops_detail::VerifyTableColumnInsertProduct(
            product, *built, version, knife.col_insert_records);
        if (!verify_why.empty()) return finish_failure(verify_why);
    }

    if (!WriteWhole(out_path, *built)) {
        return finish_failure("写不进产物: " + out_path);
    }

    for (const auto& a : added) {
        if (block_frame_handles.count(a.handle) != 0) continue;
        if (knife.clone_aux_handles.count(a.handle) != 0) continue;
        result.added_handles.push_back(a.handle);
    }
    for (const auto h : pending_delete) result.deleted_handles.push_back(h);
    result.written = true;
    for (auto& o : result.outcomes) {
        if (o.status == OpOutcome::Status::kApplied) o.verified = true;
    }
    result.detail = "操作单：新增 " + std::to_string(added.size()) + " 枚、删除 " +
                    std::to_string(pending_delete.size()) + " 枚、值级编辑 " +
                    std::to_string(value_frames.size()) + " 柄（" +
                    std::to_string(source.size()) + " → " + std::to_string(built->size()) +
                    " 字节）";
    return result;
}

}
