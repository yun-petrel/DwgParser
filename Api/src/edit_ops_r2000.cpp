#include "edit_ops_apply_internal.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/document.hpp"
#include "dwg/core/format/container_r2000.hpp"
#include "dwg/core/format/r2000_stream_rebuild.hpp"
#include "dwg/core/model/entities/mtext.hpp"
#include "dwg/core/model/entities/symbol_tables.hpp"
#include "dwg/core/model/entities/text.hpp"
#include "dwg/core/objects/edit_ops.hpp"
#include "dwg/core/objects/entity_attr_edit.hpp"
#include "dwg/core/objects/entity_layer_edit.hpp"
#include "dwg/core/objects/object_rescan.hpp"
#include "dwg/core/objects/object_stream_edit.hpp"
#include "dwg/core/objects/object_walker.hpp"
#include "dwg/core/version.hpp"
#include "edit_ops_layers_internal.hpp"
#include "write_export_internal.hpp"

namespace dwg::api {

namespace core = dwg::core;

namespace {

std::optional<std::vector<std::uint8_t>> PatchLayerRecordOpsR2000(
    const std::vector<std::uint8_t>& source, std::size_t ms_start, std::size_t body_end,
    const std::vector<edit_ops_detail::LayerRecordOp>& ops, std::string* why) {
    std::vector<std::uint8_t> cur(
        source.begin() + static_cast<std::ptrdiff_t>(ms_start),
        source.begin() + static_cast<std::ptrdiff_t>(body_end + 2));
    for (const auto& lop : ops) {
        core::objects::LayerRecordPatch patch;
        if (lop.field == edit_ops_detail::LayerRecordOp::Field::kFlags) {
            patch.has_locked = lop.has_locked;
            patch.locked = lop.locked;
            patch.has_on = lop.has_on;
            patch.on = lop.on;
            patch.has_frozen = lop.has_frozen;
            patch.frozen = lop.frozen;
        } else if (lop.field == edit_ops_detail::LayerRecordOp::Field::kColor) {
            patch.has_color = true;
            patch.color = static_cast<std::int16_t>(lop.color);
        } else {
            patch.has_ltype = true;
            patch.ltype_handle = lop.ltype_handle;
        }
        auto patched = core::objects::PatchLayerRecordFrame(
            cur, 0, core::DwgVersion::kAc1015, patch, why);
        if (!patched) return std::nullopt;
        cur = std::move(*patched);
    }
    return cur;
}

}

std::optional<std::vector<std::uint8_t>> RunR2000ValueOpsBytes(
    const std::string& source_path, const std::vector<std::uint8_t>& source,
    const std::vector<EditOp>& ops, core::DwgVersion version,
    const core::objects::GeometryEditMap& edit_map,
    const std::map<std::uint64_t, std::vector<std::size_t>>& value_op_indices,
    EditOpsResult& result, std::string* failure) {
    const auto fail = [&](std::string why) {
        if (failure != nullptr) *failure = std::move(why);
        return std::nullopt;
    };

    bool has_layer_op = false;
    bool has_other_op = false;
    for (const auto& op : ops) {
        if (op.kind == EditOp::Kind::kSetLayer || op.kind == EditOp::Kind::kSetLayerFlags ||
            op.kind == EditOp::Kind::kSetLayerColor ||
            op.kind == EditOp::Kind::kSetLayerLinetype) {
            has_layer_op = true;
        } else {
            has_other_op = true;
        }
    }
    const bool mixed_layer = has_layer_op && has_other_op;
    if (edit_map.empty() && !mixed_layer) {

        for (auto& o : result.outcomes) {
            o.status = OpOutcome::Status::kApplied;
            o.applied = true;
            o.verified = true;
        }
        result.detail = "操作单：无实效改值（同内容写出）";
        return source;
    }

    {
        core::Diagnostics pdiags;
        auto pdoc = core::Document::LoadFromBytes(source_path, source);
        bool table_rejected = false;        for (std::size_t i = 0; i < ops.size(); ++i) {
            if (ops[i].kind != EditOp::Kind::kSetTableCell) continue;
            const auto why = TableCellRejectReason(pdoc, ops[i]);
            if (why.empty()) continue;
            auto& o = result.outcomes[i];
            o.status = OpOutcome::Status::kRejected;
            o.applied = false;
            o.handle = ops[i].target;
            o.reason = why;
            table_rejected = true;
        }
        if (table_rejected) {
            return fail("操作单被拒（setTableCell 射程预判）；整单未落盘");
        }
    }
    core::Diagnostics diags;

    std::map<std::uint64_t, std::vector<std::uint8_t>> frame_patches;
    std::size_t layer_mixed_count = 0;
    if (mixed_layer) {
        auto container = core::format::ContainerR2000::TryParse(source, diags);
        if (!container) return fail("R2000 容器解析失败\n" + diags.ToText());
        std::vector<std::pair<std::uint64_t, std::uint32_t>> map_pairs;
        for (const auto& [handle, offset] : container->ObjectMap()) {
            if (offset != 0 && static_cast<std::uint64_t>(offset) + 2 < source.size()) {
                map_pairs.emplace_back(handle, offset);
            }
        }
        auto walk =
            core::objects::WalkObjects(source, map_pairs, core::DwgVersion::kAc1015, diags);
        if (walk.frames.empty()) return fail("对象流无可定位帧");
        std::map<std::uint64_t, std::size_t> frame_by_handle;
        for (std::size_t i = 0; i < walk.frames.size(); ++i)
            frame_by_handle.emplace(walk.frames[i].Handle(), i);

        const auto doc = core::Document::LoadFromBytes(source_path, source);
        std::map<std::string, std::uint64_t> layer_by_name;
        std::map<std::string, std::uint64_t> ltype_by_name;
        std::set<std::uint64_t> layer_record_handles;
        for (const auto& t : doc.TableObjects()) {
            if (const auto* lr = dynamic_cast<const core::LayerRecordObject*>(t.get())) {
                layer_by_name.emplace(lr->Name(), lr->HandleId());
                layer_record_handles.insert(lr->HandleId());
            } else if (const auto* lt = dynamic_cast<const core::LtypeRecordObject*>(t.get())) {
                if (!lt->Name().empty()) ltype_by_name.emplace(lt->Name(), lt->HandleId());
            }
        }

        EditOpsResult plan_scratch;
        plan_scratch.outcomes.resize(ops.size());
        for (std::size_t i = 0; i < ops.size(); ++i) {
            auto& o = plan_scratch.outcomes[i];
            o.index = i;
            o.op_name = core::objects::EditOpName(ToCore(ops[i]).kind);
            o.status = OpOutcome::Status::kApplied;
            o.applied = true;
        }
        const std::set<std::uint64_t> empty_handles;
        edit_ops_detail::LayerEditPlan layer_plan;
        edit_ops_detail::LayerPlanContext lctx;
        lctx.ops = &ops;
        lctx.frame_by_handle = &frame_by_handle;
        lctx.pending_delete = &empty_handles;
        lctx.value_op_indices = &value_op_indices;
        lctx.transform_handles = &empty_handles;
        lctx.layer_by_name = &layer_by_name;
        lctx.layer_record_handles = &layer_record_handles;
        lctx.ltype_by_name = &ltype_by_name;
        edit_ops_detail::PlanLayerEdits(lctx, &plan_scratch, &layer_plan);
        for (std::size_t i = 0; i < ops.size(); ++i) {
            if (plan_scratch.outcomes[i].status != OpOutcome::Status::kRejected) continue;
            auto& o = result.outcomes[i];
            o.status = OpOutcome::Status::kRejected;
            o.applied = false;
            o.reason = plan_scratch.outcomes[i].reason;
        }
        for (const auto& o : result.outcomes) {
            if (o.status == OpOutcome::Status::kRejected) {
                return fail("操作单被拒（层刀预判）；整单未落盘");
            }
        }

        const auto patch_one = [&](std::uint64_t handle, bool layer_slot,
                                   std::uint64_t target, bool locked) {
            const auto fit = frame_by_handle.find(handle);
            std::string why;
            std::optional<std::vector<std::uint8_t>> patched_frame;
            if (fit == frame_by_handle.end()) {
                why = "帧不可定位";
            } else if (layer_slot) {
                patched_frame = core::objects::PatchEntityLayerFrame(
                    source, walk.frames[fit->second].MsStart(), core::DwgVersion::kAc1015,
                    target, &why);
            } else {
                patched_frame = core::objects::PatchLayerRecordLockedFrame(
                    source, walk.frames[fit->second].MsStart(), core::DwgVersion::kAc1015,
                    locked, &why);
            }
            if (!patched_frame) {
                return "层刀帧改写失败：" + why;
            }
            frame_patches.emplace(handle, std::move(*patched_frame));
            return std::string();
        };
        for (const auto& [handle, target] : layer_plan.layer_edits) {
            const auto why = patch_one(handle, true, target, false);
            if (!why.empty()) return fail(why + "；整单未落盘");
            ++layer_mixed_count;
        }
        for (const auto& [handle, rec_ops] : layer_plan.layer_record_ops) {
            const auto fit = frame_by_handle.find(handle);
            std::string why;
            std::optional<std::vector<std::uint8_t>> patched_frame;
            if (fit == frame_by_handle.end()) {
                why = "帧不可定位";
            } else {
                patched_frame = PatchLayerRecordOpsR2000(
                    source, walk.frames[fit->second].MsStart(),
                    walk.frames[fit->second].BodyEnd(), rec_ops, &why);
            }
            if (!patched_frame) return fail("层刀帧改写失败：" + why + "；整单未落盘");
            frame_patches.emplace(handle, std::move(*patched_frame));
            ++layer_mixed_count;
        }
    }

    const auto classes = ParseClassesForEdits(source, version, diags);
    auto patched = core::objects::EditR2000ObjectStreamResizing(
        source, edit_map, diags, &classes, mixed_layer ? &frame_patches : nullptr);
    if (!patched) return fail("值级编辑失败（R2000 变长编辑）\n" + diags.ToText());

    for (const auto& [handle, idxs] : value_op_indices) {
        if (std::find(patched->edited_handles.begin(), patched->edited_handles.end(),
                      handle) == patched->edited_handles.end()) {
            return fail("句柄 0x" + Hex64(handle) +
                        " 未能应用值级编辑（实体不在本图对象流或帧解不动）");
        }
    }
    if (mixed_layer) {
        for (const auto& [handle, _] : frame_patches) {
            (void)_;
            if (std::find(patched->edited_handles.begin(), patched->edited_handles.end(),
                          handle) == patched->edited_handles.end()) {
                return fail("句柄 0x" + Hex64(handle) +
                            " 未能应用层刀补丁（实体不在本图对象流）");
            }
        }
    }
    result.detail = "操作单：值级编辑 " + std::to_string(value_op_indices.size()) +
                    " 柄" + (mixed_layer ? " + 层刀 " + std::to_string(layer_mixed_count) +
                                              " 枚"
                                         : std::string()) +
                    "（" + std::to_string(source.size()) + " → " +
                    std::to_string(patched->content.size()) + " 字节）";
    return patched->content;
}

bool ApplyR2000ValueOps(const std::string& source_path, const std::string& out_path,
                        const std::vector<EditOp>& ops, core::DwgVersion version,
                        const core::objects::GeometryEditMap& edit_map,
                        const std::map<std::uint64_t, std::vector<std::size_t>>& value_op_indices,
                        EditOpsResult& result, std::string* failure) {
    const auto fail = [&](std::string why) {
        if (failure != nullptr) *failure = std::move(why);
        return true;
    };
    bool has_layer_op = false;
    bool has_other_op = false;
    for (const auto& op : ops) {
        if (op.kind == EditOp::Kind::kSetLayer || op.kind == EditOp::Kind::kSetLayerFlags ||
            op.kind == EditOp::Kind::kSetLayerColor ||
            op.kind == EditOp::Kind::kSetLayerLinetype) {
            has_layer_op = true;
        } else {
            has_other_op = true;
        }
    }
    if (has_layer_op && !has_other_op) {
        return ApplyR2000LayerOps(source_path, out_path, ops, result, failure);
    }
    bool source_ok = false;
    const auto source = ReadWhole(source_path, &source_ok);
    if (!source_ok) return fail("读不进源文件: " + source_path);
    auto bytes = RunR2000ValueOpsBytes(source_path, source, ops, version, edit_map,
                                       value_op_indices, result, failure);
    if (!bytes) return true;
    if (!WriteWhole(out_path, *bytes)) return fail("写不进产物: " + out_path);
    result.written = true;
    for (auto& o : result.outcomes) {
        o.status = OpOutcome::Status::kApplied;
        o.applied = true;
        o.verified = true;
    }
    return true;
}

EditOpsResult ApplyEditOpsR2000(const std::string& source_path, const std::string& out_path,
                                const std::vector<EditOp>& ops) {
    EditOpsResult result;
    result.ops_total = static_cast<int>(ops.size());
    const auto fail = [&result](std::string reason, std::string detail) {
        result.detail = std::move(detail);
        if (!result.outcomes.empty()) return result;
        OpOutcome o;
        o.op_name = "apply";
        o.reason = std::move(reason);
        result.outcomes.push_back(std::move(o));
        return result;
    };
    if (ops.empty()) return fail("操作单为空", "操作单为空");
    bool ok = false;
    const auto source = ReadWhole(source_path, &ok);
    if (!ok || source.size() < 6) return fail("读不进源文件", "读不进源文件: " + source_path);
    const auto version = core::ParseVersionSignature(
        std::string_view(reinterpret_cast<const char*>(source.data()), 6));
    if (version != core::DwgVersion::kAc1015) {
        return fail("R2000 腿版本不符", "R2000 腿只接 AC1015，本文件是 " +
                                            std::string(core::VersionSignature(version)));
    }

    core::Diagnostics diags;
    auto container = core::format::ContainerR2000::TryParse(source, diags);
    if (!container) return fail("容器解析失败", "R2000 容器解析失败\n" + diags.ToText());
    std::vector<std::pair<std::uint64_t, std::uint32_t>> map_pairs;
    for (const auto& [handle, offset] : container->ObjectMap()) {
        if (offset != 0 && static_cast<std::uint64_t>(offset) + 2 < source.size()) {
            map_pairs.emplace_back(handle, offset);
        }
    }
    core::Diagnostics walk_diags;
    auto walk = core::objects::WalkObjects(source, map_pairs, version, walk_diags);
    if (walk.frames.empty()) return fail("对象流无可定位帧", "对象流无可定位帧");
    std::map<std::uint64_t, std::size_t> frame_by_handle;
    std::uint64_t max_handle = 0;
    for (std::size_t i = 0; i < walk.frames.size(); ++i) {
        frame_by_handle.emplace(walk.frames[i].Handle(), i);
        if (walk.frames[i].Handle() > max_handle) max_handle = walk.frames[i].Handle();
    }

    core::objects::FrameContext ctx;
    std::map<std::string, std::uint64_t> layer_by_name;
    std::map<std::string, std::uint64_t> ltype_by_name;
    std::set<std::uint64_t> layer_record_handles;
    std::set<std::uint64_t> style_record_handles;
    {
        auto doc = core::Document::LoadFromBytes(source_path, source);
        for (const auto& e : doc.Entities()) {
            if (!e) continue;
            if (ctx.layer_handle == 0 && e->LayerHandle() != 0) ctx.layer_handle = e->LayerHandle();
            if (ctx.style_handle == 0) {
                const auto et = e->Type();
                if (et == core::EntityType::kText || et == core::EntityType::kAttrib ||
                    et == core::EntityType::kAttDef) {
                    ctx.style_handle = static_cast<const core::TextBase&>(*e).StyleHandle();
                } else if (et == core::EntityType::kMText) {
                    ctx.style_handle = static_cast<const core::MText&>(*e).StyleHandle();
                }
            }
            if (ctx.layer_handle != 0 && ctx.style_handle != 0) break;
        }

        for (const auto& t : doc.TableObjects()) {
            if (const auto* lr = dynamic_cast<const core::LayerRecordObject*>(t.get())) {
                layer_by_name.emplace(lr->Name(), lr->HandleId());
                layer_record_handles.insert(lr->HandleId());
            } else if (const auto* lt = dynamic_cast<const core::LtypeRecordObject*>(t.get())) {
                if (!lt->Name().empty()) ltype_by_name.emplace(lt->Name(), lt->HandleId());
            }
            if (dynamic_cast<const core::StyleRecordObject*>(t.get()) != nullptr) {
                style_record_handles.insert(t->HandleId());
            }
        }

        for (const auto& t : doc.TableObjects()) {
            if (dynamic_cast<const core::DimStyleRecordObject*>(t.get()) != nullptr) {
                ctx.dimstyle_handle = t->HandleId();
                break;
            }
        }

        for (const auto& t : doc.TableObjects()) {
            if (const auto* ar = dynamic_cast<const core::AppidRecordObject*>(t.get());
                ar != nullptr && ar->Name() == "ACAD") {
                ctx.acad_appid_handle = ar->HandleId();
                break;
            }
        }
    }

    std::set<std::uint64_t> pending_delete;
    std::set<std::uint64_t> used_new_handles;
    std::vector<core::objects::EditOpsReport::Added> added;

    std::vector<core::format::R2000FrameOp> layer_frame_ops;

    edit_ops_detail::LayerEditPlan layer_plan;
    std::map<std::size_t, std::string> layer_rejects;
    {
        std::set<std::uint64_t> planned_delete;
        for (const auto& op : ops) {
            if (op.kind == EditOp::Kind::kDelete &&
                frame_by_handle.count(op.target) != 0) {
                planned_delete.insert(op.target);
            }
        }
        EditOpsResult plan_scratch;
        plan_scratch.outcomes.resize(ops.size());
        for (std::size_t i = 0; i < ops.size(); ++i) {
            auto& po = plan_scratch.outcomes[i];
            po.index = i;
            po.op_name = core::objects::EditOpName(ToCore(ops[i]).kind);
            po.status = OpOutcome::Status::kApplied;
            po.applied = true;
        }
        const std::set<std::uint64_t> empty_handles;
        const std::map<std::uint64_t, std::vector<std::size_t>> empty_indices;
        edit_ops_detail::LayerPlanContext lctx;
        lctx.ops = &ops;
        lctx.frame_by_handle = &frame_by_handle;
        lctx.pending_delete = &planned_delete;
        lctx.value_op_indices = &empty_indices;
        lctx.transform_handles = &empty_handles;
        lctx.layer_by_name = &layer_by_name;
        lctx.layer_record_handles = &layer_record_handles;
        lctx.ltype_by_name = &ltype_by_name;
        edit_ops_detail::PlanLayerEdits(lctx, &plan_scratch, &layer_plan);
        for (std::size_t i = 0; i < ops.size(); ++i) {
            if (plan_scratch.outcomes[i].status == OpOutcome::Status::kRejected) {
                layer_rejects.emplace(i, plan_scratch.outcomes[i].reason);
            }
        }
    }

    for (std::size_t i = 0; i < ops.size(); ++i) {
        const auto& op = ops[i];
        core::objects::EditOp core_op = ToCore(op);
        OpOutcome o;
        o.index = i;
        o.op_name = core::objects::EditOpName(core_op.kind);
        if (op.kind == EditOp::Kind::kDelete) {
            const auto hex = [](std::uint64_t h) {
                static const char* kD = "0123456789ABCDEF";
                std::string s;
                do { s.insert(s.begin(), kD[h & 0xF]); h >>= 4; } while (h != 0);
                return s;
            };
            if (frame_by_handle.find(op.target) == frame_by_handle.end()) {
                o.reason = "句柄 0x" + hex(op.target) + " 不在本图对象流";
            } else if (pending_delete.count(op.target) != 0) {
                o.reason = "句柄在本单内被重复删除";
            } else {
                pending_delete.insert(op.target);
                o.applied = true;
                o.status = OpOutcome::Status::kApplied;
                o.handle = op.target;
            }
            result.outcomes.push_back(std::move(o));
            continue;
        }
        if (core_op.kind == core::objects::EditOp::Kind::kAddBlockDefinition) {

            o.reason =
                "射程外：addBlockDefinition 只在 AC1018 / AC1021 / R2010+ 目标上放行"
                "（当前目标 AC1015）—— AC1015 是 R2000 骨架（无 BL num_owned），未取证。";
            result.outcomes.push_back(std::move(o));
            continue;
        }
        if (core_op.kind == core::objects::EditOp::Kind::kSetLayer ||
            core_op.kind == core::objects::EditOp::Kind::kSetLayerFlags ||
            core_op.kind == core::objects::EditOp::Kind::kSetLayerColor ||
            core_op.kind == core::objects::EditOp::Kind::kSetLayerLinetype) {

            const auto rit = layer_rejects.find(i);
            if (rit != layer_rejects.end()) {
                o.reason = rit->second;
                result.outcomes.push_back(std::move(o));
                continue;
            }
            const bool is_slot = core_op.kind == core::objects::EditOp::Kind::kSetLayer;
            std::uint64_t layer_target = 0;
            if (is_slot) {
                const auto pit = layer_plan.layer_edits.find(op.target);
                if (pit == layer_plan.layer_edits.end()) {
                    o.reason = "层刀计划缺席（内部账不一致）";
                    result.outcomes.push_back(std::move(o));
                    continue;
                }
                layer_target = pit->second;
            }
            const auto fit = frame_by_handle.find(op.target);
            std::string why;
            std::optional<std::vector<std::uint8_t>> patched;
            if (fit == frame_by_handle.end()) {
                why = "帧不可定位";
            } else if (is_slot) {
                patched = core::objects::PatchEntityLayerFrame(
                    source, walk.frames[fit->second].MsStart(), core::DwgVersion::kAc1015,
                    layer_target, &why);
            } else {
                const auto pit = layer_plan.layer_record_ops.find(op.target);
                if (pit == layer_plan.layer_record_ops.end()) {
                    o.reason = "层刀计划缺席（内部账不一致）";
                    result.outcomes.push_back(std::move(o));
                    continue;
                }
                patched = PatchLayerRecordOpsR2000(
                    source, walk.frames[fit->second].MsStart(),
                    walk.frames[fit->second].BodyEnd(), pit->second, &why);
            }
            if (!patched) {
                o.reason = "层刀帧改写失败：" + why;
                result.outcomes.push_back(std::move(o));
                continue;
            }
            core::format::R2000FrameOp fo;
            fo.kind = core::format::R2000FrameOp::Kind::kReplace;
            fo.old_offset = walk.frames[fit->second].MsStart();
            fo.bytes = std::move(*patched);
            layer_frame_ops.push_back(std::move(fo));
            o.applied = true;
            o.status = OpOutcome::Status::kApplied;
            o.handle = op.target;
            result.outcomes.push_back(std::move(o));
            continue;
        }
        std::uint64_t handle = op.at_handle;
        if (handle == 0) handle = max_handle + 1;
        if (handle <= max_handle || frame_by_handle.count(handle) != 0 ||
            used_new_handles.count(handle) != 0) {
            o.reason = "落点句柄须为本图最大句柄之上的新句柄（尾接）";
            result.outcomes.push_back(std::move(o));
            continue;
        }
        core::objects::FrameContext frame_ctx = ctx;

        if (core_op.kind == core::objects::EditOp::Kind::kAddText ||
            core_op.kind == core::objects::EditOp::Kind::kAddMText) {
            if (op.block_header_handle != 0) {
                if (style_record_handles.count(op.block_header_handle) == 0) {
                    o.status = OpOutcome::Status::kRejected;
                    o.applied = false;
                    o.reason = "文字样式句柄不在本图 STYLE 表";
                    result.outcomes.push_back(std::move(o));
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
                result.outcomes.push_back(std::move(o));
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
                result.outcomes.push_back(std::move(o));
                continue;
            }
        }

        std::int16_t type_code = TypeCodeOf(op.kind);
        if (core_op.kind == core::objects::EditOp::Kind::kAddDimension) {
            type_code = core::objects::DimensionTypeCode(core_op.dim_kind);
            if (type_code == 0) {
                o.reason = "射程外：addDimension.kind=「" + core_op.dim_kind +
                           "」不合法（linear/aligned/angular/radius/diameter）";
                result.outcomes.push_back(std::move(o));
                continue;
            }
        }
        std::string why;
        auto frame = core::objects::BuildEntityFrame(version, handle, type_code,
                                                     core_op, frame_ctx, &why);
        if (!frame) {
            o.reason = why.empty() ? "帧发射失败" : why;
            result.outcomes.push_back(std::move(o));
            continue;
        }
        used_new_handles.insert(handle);
        max_handle = handle;
        o.applied = true;
        o.status = OpOutcome::Status::kApplied;
        o.handle = handle;
        added.push_back({handle, type_code, std::move(*frame)});
        result.outcomes.push_back(std::move(o));
    }
    for (const auto& o : result.outcomes) {
        if (o.applied) continue;
        for (auto& r : result.outcomes) {
            if (r.applied) {
                r.applied = false;
                r.status = OpOutcome::Status::kUnapplied;
                r.handle = 0;
                r.reason = "同单内有他枚被拒，整体不落盘";
            }
        }

        result.rejected = static_cast<int>(std::count_if(
            result.outcomes.begin(), result.outcomes.end(),
            [](const OpOutcome& x) { return x.status == OpOutcome::Status::kRejected; }));
        result.detail = "操作单被拒（第 " + std::to_string(o.index + 1) + " 枚 " +
                        o.op_name + "：" + o.reason + "）；整单未落盘";
        return result;
    }

    std::vector<core::format::R2000FrameOp> frame_ops;
    frame_ops.reserve(pending_delete.size() + added.size() + layer_frame_ops.size());
    for (auto& fo : layer_frame_ops) frame_ops.push_back(std::move(fo));
    for (const auto& f : walk.frames) {
        if (pending_delete.count(f.Handle()) == 0) continue;
        core::format::R2000FrameOp fo;
        fo.kind = core::format::R2000FrameOp::Kind::kDelete;
        fo.old_offset = f.MsStart();
        frame_ops.push_back(std::move(fo));
    }
    for (const auto& a : added) {
        core::format::R2000FrameOp fo;
        fo.kind = core::format::R2000FrameOp::Kind::kAppend;
        fo.handle = a.handle;
        fo.bytes = a.frame;
        frame_ops.push_back(std::move(fo));
    }
    auto built = core::format::RebuildR2000FileWithFrameOps(source, frame_ops, diags);
    if (!built) {
        return fail("容器重建失败",
                    "R2000 帧级操作重建失败（" + std::to_string(diags.Count()) +
                        " 条诊断）\n" + diags.ToText());
    }
    if (!WriteWhole(out_path, *built)) {
        return fail("写不进产物", "写不进产物: " + out_path);
    }
    for (const auto& a : added) result.added_handles.push_back(a.handle);
    for (const auto h : pending_delete) result.deleted_handles.push_back(h);
    result.written = true;
    result.detail = "操作单（R2000）：新增 " + std::to_string(added.size()) + " 枚、删除 " +
                    std::to_string(pending_delete.size()) + " 枚（" +
                    std::to_string(source.size()) + " → " + std::to_string(built->size()) +
                    " 字节）";
    return result;
}

std::optional<std::vector<std::uint8_t>> RunR2000LayerOps(
    const std::string& source_path, const std::vector<std::uint8_t>& source,
    const std::vector<EditOp>& ops, EditOpsResult& result, std::string* failure) {
    const auto fail = [&](std::string why) {
        if (failure != nullptr) *failure = std::move(why);
        return std::nullopt;
    };

    core::Diagnostics diags;
    auto container = core::format::ContainerR2000::TryParse(source, diags);
    if (!container) return fail("R2000 容器解析失败\n" + diags.ToText());
    std::vector<std::pair<std::uint64_t, std::uint32_t>> map_pairs;
    for (const auto& [handle, offset] : container->ObjectMap()) {
        if (offset != 0 && static_cast<std::uint64_t>(offset) + 2 < source.size()) {
            map_pairs.emplace_back(handle, offset);
        }
    }
    auto walk =
        core::objects::WalkObjects(source, map_pairs, core::DwgVersion::kAc1015, diags);
    if (walk.frames.empty()) return fail("对象流无可定位帧");
    std::map<std::uint64_t, std::size_t> frame_by_handle;
    for (std::size_t i = 0; i < walk.frames.size(); ++i) {
        frame_by_handle.emplace(walk.frames[i].Handle(), i);
    }

    const auto doc = core::Document::LoadFromBytes(source_path, source);
    std::map<std::string, std::uint64_t> layer_by_name;
    std::map<std::string, std::uint64_t> ltype_by_name;
    std::set<std::uint64_t> layer_record_handles;
    for (const auto& t : doc.TableObjects()) {
        if (const auto* lr = dynamic_cast<const core::LayerRecordObject*>(t.get())) {
            layer_by_name.emplace(lr->Name(), lr->HandleId());
            layer_record_handles.insert(lr->HandleId());
        } else if (const auto* lt = dynamic_cast<const core::LtypeRecordObject*>(t.get())) {
            if (!lt->Name().empty()) ltype_by_name.emplace(lt->Name(), lt->HandleId());
        }
    }

    const std::set<std::uint64_t> empty_handles;
    const std::map<std::uint64_t, std::vector<std::size_t>> empty_indices;
    edit_ops_detail::LayerEditPlan plan;
    edit_ops_detail::LayerPlanContext lctx;
    lctx.ops = &ops;
    lctx.frame_by_handle = &frame_by_handle;
    lctx.pending_delete = &empty_handles;
    lctx.value_op_indices = &empty_indices;
    lctx.transform_handles = &empty_handles;
    lctx.layer_by_name = &layer_by_name;
    lctx.layer_record_handles = &layer_record_handles;
    lctx.ltype_by_name = &ltype_by_name;
    edit_ops_detail::PlanLayerEdits(lctx, &result, &plan);
    for (const auto& o : result.outcomes) {
        if (o.status == OpOutcome::Status::kRejected) {
            return fail("操作单被拒（层刀预判）；整单未落盘");
        }
    }
    if (plan.layer_edits.empty() && plan.layer_record_ops.empty() &&
        plan.layer_flag_edits.empty()) {
        return fail("层刀无实效编辑");
    }

    const auto mark_unapplied = [&](std::uint64_t handle,
                                    const std::map<std::uint64_t, std::vector<std::size_t>>& idx,
                                    const std::string& why) {
        const auto iit = idx.find(handle);
        if (iit == idx.end()) return;
        for (const auto i : iit->second) {
            auto& o = result.outcomes[i];
            o.status = OpOutcome::Status::kUnapplied;
            o.applied = false;
            o.reason = why;
        }
    };
    std::vector<core::format::R2000FrameReplacement> replacements;
    bool patch_failed = false;
    for (const auto& [handle, target] : plan.layer_edits) {
        const auto fit = frame_by_handle.find(handle);
        std::string why;
        std::optional<std::vector<std::uint8_t>> patched;
        if (fit == frame_by_handle.end()) {
            why = "帧不可定位";
        } else {
            patched = core::objects::PatchEntityLayerFrame(
                source, walk.frames[fit->second].MsStart(), core::DwgVersion::kAc1015,
                target, &why);
        }
        if (!patched) {
            mark_unapplied(handle, plan.layer_op_indices, "层刀帧改写失败：" + why);
            patch_failed = true;
            continue;
        }
        core::format::R2000FrameReplacement rep;
        rep.old_offset = static_cast<std::uint32_t>(walk.frames[fit->second].MsStart());
        rep.bytes = std::move(*patched);
        replacements.push_back(std::move(rep));
    }
    for (const auto& [handle, rec_ops] : plan.layer_record_ops) {
        const auto fit = frame_by_handle.find(handle);
        std::string why;
        std::optional<std::vector<std::uint8_t>> patched;
        if (fit == frame_by_handle.end()) {
            why = "帧不可定位";
        } else {
            patched = PatchLayerRecordOpsR2000(source, walk.frames[fit->second].MsStart(),
                                               walk.frames[fit->second].BodyEnd(), rec_ops,
                                               &why);
        }
        if (!patched) {
            mark_unapplied(handle, plan.layer_record_op_indices, "层刀帧改写失败：" + why);
            patch_failed = true;
            continue;
        }
        core::format::R2000FrameReplacement rep;
        rep.old_offset = static_cast<std::uint32_t>(walk.frames[fit->second].MsStart());
        rep.bytes = std::move(*patched);
        replacements.push_back(std::move(rep));
    }
    if (patch_failed) return fail("层刀帧改写失败；整单未落盘");

    auto built = core::format::RebuildR2000FileWithFrameReplacements(source, replacements, diags);
    if (!built) return fail("R2000 层刀重建失败\n" + diags.ToText());
    result.detail = "操作单（R2000）：setLayer " + std::to_string(plan.layer_edits.size()) +
                    " 枚、setLayerFlags " + std::to_string(plan.layer_flag_edits.size()) +
                    " 枚（" + std::to_string(source.size()) + " → " +
                    std::to_string(built->size()) + " 字节）";
    return built;
}

bool ApplyR2000LayerOps(const std::string& source_path, const std::string& out_path,
                        const std::vector<EditOp>& ops, EditOpsResult& result,
                        std::string* failure) {
    const auto fail = [&](std::string why) {
        if (failure != nullptr) *failure = std::move(why);
        return true;
    };
    bool source_ok = false;
    const auto source = ReadWhole(source_path, &source_ok);
    if (!source_ok) return fail("读不进源文件: " + source_path);
    auto bytes = RunR2000LayerOps(source_path, source, ops, result, failure);
    if (!bytes) return true;
    if (!WriteWhole(out_path, *bytes)) return fail("写不进产物: " + out_path);
    result.written = true;
    for (auto& o : result.outcomes) {
        if (o.status == OpOutcome::Status::kApplied) o.verified = true;
    }
    return true;
}

}
