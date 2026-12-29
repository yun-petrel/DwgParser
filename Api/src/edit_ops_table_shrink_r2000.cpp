#include "edit_ops_apply_internal.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/document.hpp"
#include "dwg/core/format/container_r2000.hpp"
#include "dwg/core/format/r2000_stream_rebuild.hpp"
#include "dwg/core/model/entities/table.hpp"
#include "dwg/core/objects/entity_frame_reencoder.hpp"
#include "dwg/core/objects/object_walker.hpp"
#include "dwg/core/version.hpp"
#include "edit_ops_table_block_shrink.hpp"
#include "edit_ops_table_row_shrink.hpp"
#include "write_export_internal.hpp"

namespace dwg::api {

namespace core = dwg::core;

namespace {

std::string VerifyR2000TableShrinkProduct(
    const core::Document& product_doc, const std::vector<std::uint8_t>& product_bytes,
    const std::vector<edit_ops_detail::TableRowShrinkRecord>& records) {
    core::Diagnostics diags;
    auto container = core::format::ContainerR2000::TryParse(product_bytes, diags);
    if (!container) return "自证不合：R2000 产物容器解析失败";
    std::vector<std::pair<std::uint64_t, std::uint32_t>> map_pairs;
    for (const auto& [handle, offset] : container->ObjectMap()) {
        if (offset != 0 && static_cast<std::uint64_t>(offset) + 2 < product_bytes.size()) {
            map_pairs.emplace_back(handle, offset);
        }
    }
    auto walk = core::objects::WalkObjects(product_bytes, map_pairs,
                                           core::DwgVersion::kAc1015, diags);
    std::map<std::uint64_t, std::size_t> by_handle;
    for (std::size_t i = 0; i < walk.frames.size(); ++i) {
        by_handle.emplace(walk.frames[i].Handle(), i);
    }
    const auto slice = [&](std::uint64_t handle, std::vector<std::uint8_t>* out) {
        const auto it = by_handle.find(handle);
        if (it == by_handle.end()) return false;
        const auto& f = walk.frames[it->second];
        out->assign(product_bytes.begin() + static_cast<std::ptrdiff_t>(f.MsStart()),
                    product_bytes.begin() + static_cast<std::ptrdiff_t>(f.BodyEnd()) + 2);
        return true;
    };
    std::vector<std::string> miss;
    for (const auto& rec : records) {
        const core::Table* table = nullptr;
        for (const auto& e : product_doc.Entities()) {
            if (e != nullptr && e->HandleId() == rec.table_handle) {
                table = dynamic_cast<const core::Table*>(e.get());
                break;
            }
        }
        if (table == nullptr) {
            miss.push_back(Hex64(rec.table_handle) + " 产物回读不到 530 表实体");
            continue;
        }
        if (table->Rows() != rec.target_rows || table->Columns() != rec.cols) {
            miss.push_back(Hex64(rec.table_handle) + " 产物 " +
                           std::to_string(table->Rows()) + "×" +
                           std::to_string(table->Columns()) + " ≠ 目标 " +
                           std::to_string(rec.target_rows) + "×" +
                           std::to_string(rec.cols));
        }
        const auto& heights = table->RowHeights();
        if (heights.size() != rec.kept_row_heights.size()) {
            miss.push_back(Hex64(rec.table_handle) + " 产物行高枚数 " +
                           std::to_string(heights.size()) + " ≠ 期望 " +
                           std::to_string(rec.kept_row_heights.size()));
        } else {
            for (std::size_t r = 0; r < heights.size(); ++r) {
                if (heights[r] != rec.kept_row_heights[r]) {
                    miss.push_back(Hex64(rec.table_handle) + " 产物行高[" +
                                   std::to_string(r) + "] 不等期望");
                    break;
                }
            }
        }
        const auto& cells = table->Cells();
        if (cells.size() != rec.kept_cell_texts.size()) {
            miss.push_back(Hex64(rec.table_handle) + " 产物格数 " +
                           std::to_string(cells.size()) + " ≠ 期望 " +
                           std::to_string(rec.kept_cell_texts.size()));
        } else {
            for (std::size_t c = 0; c < cells.size(); ++c) {
                if (cells[c].text != rec.kept_cell_texts[c]) {
                    miss.push_back(Hex64(rec.table_handle) + " 产物格 " +
                                   std::to_string(c) + " 正文不等于源前缀");
                    break;
                }
            }
        }
        if (rec.content_handle != 0) {
            std::vector<std::uint8_t> got;
            if (!slice(rec.content_handle, &got)) {
                miss.push_back(Hex64(rec.content_handle) + " 产物丢伴生 531 帧");
            } else if (got != rec.content_frame) {
                miss.push_back(Hex64(rec.content_handle) + " 伴生 531 帧字节不恒等");
            }
        }
        if (rec.geometry_handle != 0) {
            std::vector<std::uint8_t> got;
            if (!slice(rec.geometry_handle, &got)) {
                miss.push_back(Hex64(rec.geometry_handle) + " 产物丢伴生 532 帧");
            } else if (got != rec.geometry_frame) {
                miss.push_back(Hex64(rec.geometry_handle) + " 伴生 532 帧字节不恒等");
            }
        }
    }
    if (miss.empty()) return {};
    std::string s = "自证不合：产物回读 ";
    for (std::size_t i = 0; i < miss.size(); ++i) {
        if (i != 0) s += "；";
        s += miss[i];
    }
    return s + "。";
}

}

bool ApplyR2000TableShrink(const std::string& source_path, const std::string& out_path,
                           const std::vector<EditOp>& ops, EditOpsResult& result,
                           std::string* failure) {
    const auto fail = [&](std::string why) {
        if (failure != nullptr) *failure = std::move(why);
        return true;
    };
    bool source_ok = false;
    const auto source = ReadWhole(source_path, &source_ok);
    if (!source_ok) return fail("读不进源文件: " + source_path);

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
    const auto classes = ParseClassesForEdits(source, core::DwgVersion::kAc1015, diags);

    const std::set<std::uint64_t> empty_handles;
    std::map<std::uint64_t, std::vector<std::uint8_t>> shrink_frames;
    std::vector<edit_ops_detail::TableRowShrinkRecord> records;
    {
        const std::string ts_why = edit_ops_detail::PlanTableRowShrinks(
            doc, source, walk.frames, core::DwgVersion::kAc1015, ops, empty_handles,
            empty_handles, empty_handles, empty_handles, &result.outcomes,
            &shrink_frames, &records);
        if (!ts_why.empty()) return fail(ts_why);
    }
    if (records.empty()) return fail("行数刀无实效编辑");

    core::objects::GeometryEditMap edit_map;
    std::map<std::uint64_t, std::vector<std::uint8_t>> value_frames;
    std::vector<ValueShift> value_shifts;
    std::set<std::uint64_t> block_drops;
    edit_ops_detail::ChainRelinkPlan chain_relink;
    {
        const std::string bs_why = edit_ops_detail::PlanTableRowShrinkBlockSyncs(
            doc, core::DwgVersion::kAc1015, records, frame_by_handle, walk.frames,
            source, empty_handles, &edit_map, &value_frames, &value_shifts,
            &block_drops, &chain_relink);
        if (!bs_why.empty()) return fail(bs_why);
    }

    std::map<std::uint64_t, std::vector<std::uint8_t>> working;
    for (const auto& f : walk.frames) {
        if (edit_map.find(f.Handle()) == edit_map.end()) continue;
        auto re = core::objects::ReencodeEntityFrame(source, f.MsStart(),
                                                     core::DwgVersion::kAc1015, diags,
                                                     &edit_map, &classes,
                                                     true);
        if (!re.has_value()) {
            return fail("行数刀块面联动失败：竖线端点改值帧重编码失败（句柄 0x" +
                        Hex64(f.Handle()) + "）");
        }
        working[f.Handle()] = std::move(re->bytes);
    }

    for (const auto& rl : chain_relink.relinks) {
        const auto fit = frame_by_handle.find(rl.handle);
        if (fit == frame_by_handle.end()) return fail("重链帧不在册（内部错误）");
        std::vector<std::uint8_t> base;
        if (const auto wit = working.find(rl.handle); wit != working.end()) {
            base = wit->second;
        } else {
            const auto& f = walk.frames[fit->second];
            base.assign(source.begin() + static_cast<std::ptrdiff_t>(f.MsStart()),
                        source.begin() + static_cast<std::ptrdiff_t>(f.BodyEnd()) + 2);
        }
        std::string why;
        auto patched = core::objects::PatchEntityChainLinks(
            base, rl.handle, core::DwgVersion::kAc1015,
            rl.has_prev ? std::optional<std::uint64_t>(rl.new_prev) : std::nullopt,
            rl.has_next ? std::optional<std::uint64_t>(rl.new_next) : std::nullopt,
            &why);
        if (!patched.has_value()) {
            return fail("行数刀块面联动失败（AC1015 邻接重链）：" + why);
        }
        working[rl.handle] = std::move(*patched);
    }

    std::map<std::uint64_t, std::vector<std::uint8_t>> replace;
    for (auto& [h, bytes] : working) replace.emplace(h, std::move(bytes));
    for (auto& [h, bytes] : value_frames) {
        if (!replace.emplace(h, std::move(bytes)).second) {
            return fail("行数刀块面联动失败：块头补丁与帧改写撞账（内部错误）");
        }
    }
    for (auto& [h, bytes] : shrink_frames) {
        if (!replace.emplace(h, std::move(bytes)).second) {
            return fail("行数刀与显示块联动撞账（内部错误）");
        }
    }
    std::vector<core::format::R2000FrameOp> frame_ops;
    for (const auto& [handle, bytes] : replace) {
        const auto fit = frame_by_handle.find(handle);
        if (fit == frame_by_handle.end()) return fail("替换帧句柄不在册（内部错误）");
        core::format::R2000FrameOp fo;
        fo.kind = core::format::R2000FrameOp::Kind::kReplace;
        fo.old_offset = walk.frames[fit->second].MsStart();
        fo.bytes = bytes;
        frame_ops.push_back(std::move(fo));
    }
    for (const auto h : block_drops) {
        const auto fit = frame_by_handle.find(h);
        if (fit == frame_by_handle.end()) return fail("弃枚句柄不在册（内部错误）");
        core::format::R2000FrameOp fo;
        fo.kind = core::format::R2000FrameOp::Kind::kDelete;
        fo.old_offset = walk.frames[fit->second].MsStart();
        frame_ops.push_back(std::move(fo));
    }

    auto built = core::format::RebuildR2000FileWithFrameOps(source, frame_ops, diags);
    if (!built) {
        return fail("R2000 行数刀重建失败（" + std::to_string(diags.Count()) +
                    " 条诊断）\n" + diags.ToText());
    }
    {
        auto product = core::Document::LoadFromBytes(out_path, *built);
        const std::string verify_why =
            VerifyR2000TableShrinkProduct(product, *built, records);
        if (!verify_why.empty()) return fail(verify_why);
    }
    if (!WriteWhole(out_path, *built)) return fail("写不进产物: " + out_path);
    result.written = true;
    for (auto& o : result.outcomes) {
        if (o.status == OpOutcome::Status::kApplied) {
            o.applied = true;
            o.verified = true;
        }
    }
    result.deleted_handles.assign(block_drops.begin(), block_drops.end());
    result.detail = "操作单（R2000）：setTableRowCount " + std::to_string(records.size()) +
                    " 枚、块面联动弃 " + std::to_string(block_drops.size()) + " 枚、重链 " +
                    std::to_string(chain_relink.relinks.size()) + " 枚（" +
                    std::to_string(source.size()) + " → " + std::to_string(built->size()) +
                    " 字节）";
    return true;
}

}
