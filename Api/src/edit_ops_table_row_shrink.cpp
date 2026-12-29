#include "edit_ops_table_row_shrink.hpp"

#include <utility>

#include "dwg/core/objects/table_row_shrink.hpp"
#include "edit_ops_apply_internal.hpp"
#include "edit_ops_table_shared.hpp"

namespace dwg::api::edit_ops_detail {
namespace {

namespace core = dwg::core;

std::string Hex64(std::uint64_t v) {
    static const char* kD = "0123456789ABCDEF";
    std::string s;
    do {
        s.insert(s.begin(), kD[v & 0xF]);
        v >>= 4;
    } while (v != 0);
    return "0x" + s;
}

}

std::string PlanTableRowShrinks(
    const core::Document& doc, const std::vector<std::uint8_t>& objects,
    const std::vector<core::objects::ObjectFrame>& frames, core::DwgVersion version,
    const std::vector<EditOp>& ops, const std::set<std::uint64_t>& value_edit_handles,
    const std::set<std::uint64_t>& pending_delete,
    const std::set<std::uint64_t>& layer_edit_handles,
    const std::set<std::uint64_t>& already_frame_knives,
    std::vector<OpOutcome>* outcomes,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* shrink_frames,
    std::vector<TableRowShrinkRecord>* records) {
    const auto by_handle = IndexTableFrames(frames);
    std::set<std::uint64_t> already = already_frame_knives;
    std::string failure;
    for (std::size_t i = 0; i < ops.size(); ++i) {
        if (ops[i].kind != EditOp::Kind::kSetTableRowCount) continue;
        const core::objects::EditOp core_op = ToCore(ops[i]);
        OpOutcome& o = (*outcomes)[i];
        const auto reject = [&](std::uint64_t h, std::string why) {
            o.status = OpOutcome::Status::kRejected;
            o.applied = false;
            o.handle = h;
            o.reason = std::move(why);
            if (failure.empty()) {
                failure = "操作单被拒（第 " + std::to_string(o.index + 1) + " 枚 " +
                          o.op_name + "：" + o.reason + "）；整单未落盘";
            }
        };
        const std::uint64_t h = core_op.target;
        const int target_rows = core_op.table_rows;

        if (pending_delete.count(h) != 0) {
            reject(h, "delete 与同柄行数刀逐帧互斥（须分单）");
            continue;
        }
        if (value_edit_handles.count(h) != 0) {
            reject(h, "行数刀与同柄值级刀（setTableCell/transformEntity 等）逐帧互斥（须分单）");
            continue;
        }
        if (layer_edit_handles.count(h) != 0) {
            reject(h, "行数刀与同柄层刀逐帧互斥（须分单）");
            continue;
        }
        if (already.count(h) != 0) {
            reject(h, "同柄已有整帧刀（transplantTable/addTableClone/setTableRowCount）登记"
                      " ⇒ 逐帧互斥（须分单）");
            continue;
        }

        std::vector<std::uint8_t> frame;
        if (!SliceTableFrame(objects, by_handle, h, &frame)) {
            reject(h, "句柄 " + Hex64(h) + " 不在本图对象流");
            continue;
        }
        const core::Table* table = FindTable(doc, h);
        if (table == nullptr) {
            reject(h, "句柄 " + Hex64(h) + " 不是 ACAD_TABLE(530) 实体");
            continue;
        }

        const std::int64_t frame_start_bit =
            static_cast<std::int64_t>(by_handle.at(h).MsStart()) * 8;
        core::objects::TableRowShrinkPlan plan;
        std::string why;
        if (!core::objects::PlanTableRowShrink(frame, version, *table, frame_start_bit,
                                               target_rows, &plan, &why)) {
            reject(h, why);
            continue;
        }
        std::vector<std::uint8_t> built;
        if (!core::objects::BuildShrunkTableFrame(frame, version, *table, frame_start_bit,
                                                  target_rows, &built, &why)) {
            reject(h, why);
            continue;
        }

        TableRowShrinkRecord rec;
        rec.table_handle = h;
        rec.orig_rows = plan.orig_rows;
        rec.target_rows = target_rows;
        rec.cols = plan.cols;
        const auto& link = table->Companion();
        if (link.bound) {
            const core::TableContent* content = FindTableContent(doc, link.content_handle);
            if (content == nullptr) {
                reject(h, "伴生 531 " + Hex64(link.content_handle) + " 投影解不出"
                          " ⇒ 半面缩行宁可不改");
                continue;
            }

            if (static_cast<int>(content->Columns().size()) != plan.cols ||
                static_cast<int>(content->Rows().size()) < target_rows) {
                reject(h, "伴生 531 行列与 530 不配对（531 " +
                              std::to_string(content->Rows().size()) + "×" +
                              std::to_string(content->Columns().size()) + " vs 530 " +
                              std::to_string(target_rows) + "×" + std::to_string(plan.cols) +
                              "）⇒ 半面缩行宁可不改");
                continue;
            }
            rec.content_handle = link.content_handle;
            rec.geometry_handle = link.geometry_handle;
            if (!SliceTableFrame(objects, by_handle, link.content_handle, &rec.content_frame)) {
                reject(h, "伴生 531 帧 " + Hex64(link.content_handle) +
                              " 切不出 ⇒ 半面缩行宁可不改");
                continue;
            }
            if (link.geometry_handle != 0 &&
                !SliceTableFrame(objects, by_handle, link.geometry_handle, &rec.geometry_frame)) {
                reject(h, "伴生 532 帧 " + Hex64(link.geometry_handle) +
                              " 切不出 ⇒ 半面缩行宁可不改");
                continue;
            }
        }

        const std::size_t keep = static_cast<std::size_t>(target_rows) * plan.cols;
        for (std::size_t c = 0; c < keep && c < table->Cells().size(); ++c) {
            rec.kept_cell_texts.push_back(table->Cells()[c].text);
        }
        const auto& heights = table->RowHeights();
        for (int r = 0; r < target_rows && r < static_cast<int>(heights.size()); ++r) {
            rec.kept_row_heights.push_back(heights[static_cast<std::size_t>(r)]);
        }
        already.insert(h);
        shrink_frames->emplace(h, std::move(built));
        o.handle = h;
        records->push_back(std::move(rec));
    }
    return failure;
}

std::string VerifyTableRowShrinkProduct(const core::Document& product_doc,
                                        const std::vector<std::uint8_t>& product_bytes,
                                        core::DwgVersion version,
                                        const std::vector<TableRowShrinkRecord>& records) {
    std::vector<std::uint8_t> objects;
    std::vector<std::uint8_t> handles;
    std::string why;
    if (!ParseTableSections(product_bytes, version, &objects, &handles, &why)) return why;
    std::vector<core::objects::ObjectFrame> frames;
    if (!WalkTableFrames(objects, handles, version, &frames, &why)) return why;
    const auto by_handle = IndexTableFrames(frames);
    std::vector<std::string> miss;
    for (const auto& rec : records) {
        const core::Table* table = FindTable(product_doc, rec.table_handle);
        if (table == nullptr) {
            miss.push_back(Hex64(rec.table_handle) + " 产物回读不到 530 表实体");
            continue;
        }

        if (table->Rows() != rec.target_rows || table->Columns() != rec.cols) {
            miss.push_back(Hex64(rec.table_handle) + " 产物 " +
                           std::to_string(table->Rows()) + "×" +
                           std::to_string(table->Columns()) + " ≠ 目标 " +
                           std::to_string(rec.target_rows) + "×" + std::to_string(rec.cols));
        }

        const auto& heights = table->RowHeights();
        if (heights.size() != rec.kept_row_heights.size()) {
            miss.push_back(Hex64(rec.table_handle) + " 产物行高枚数 " +
                           std::to_string(heights.size()) + " ≠ 期望 " +
                           std::to_string(rec.kept_row_heights.size()));
        } else {
            for (std::size_t r = 0; r < heights.size(); ++r) {
                if (heights[r] != rec.kept_row_heights[r]) {
                    miss.push_back(Hex64(rec.table_handle) + " 产物行高[" + std::to_string(r) +
                                   "] 不等期望");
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
                    miss.push_back(Hex64(rec.table_handle) + " 产物格 " + std::to_string(c) +
                                   " 正文不等于源前缀");
                    break;
                }
            }
        }

        if (rec.content_handle != 0) {
            std::vector<std::uint8_t> got;
            if (!SliceTableFrame(objects, by_handle, rec.content_handle, &got)) {
                miss.push_back(Hex64(rec.content_handle) + " 产物丢伴生 531 帧");
            } else if (got != rec.content_frame) {
                miss.push_back(Hex64(rec.content_handle) + " 伴生 531 帧字节不恒等");
            }
        }
        if (rec.geometry_handle != 0) {
            std::vector<std::uint8_t> got;
            if (!SliceTableFrame(objects, by_handle, rec.geometry_handle, &got)) {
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

std::string PlanTableRowRemoves(
    const core::Document& doc, const std::vector<std::uint8_t>& objects,
    const std::vector<core::objects::ObjectFrame>& frames, core::DwgVersion version,
    const std::vector<EditOp>& ops, const std::set<std::uint64_t>& value_edit_handles,
    const std::set<std::uint64_t>& pending_delete,
    const std::set<std::uint64_t>& layer_edit_handles,
    const std::set<std::uint64_t>& already_frame_knives,
    std::vector<OpOutcome>* outcomes,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* remove_frames,
    std::vector<TableRowRemoveRecord>* records) {

    std::set<std::uint64_t> shrink_targets;
    for (const auto& op : ops) {
        if (op.kind == EditOp::Kind::kSetTableRowCount) shrink_targets.insert(op.target);
    }
    const auto by_handle = IndexTableFrames(frames);
    std::set<std::uint64_t> already = already_frame_knives;
    std::string failure;
    for (std::size_t i = 0; i < ops.size(); ++i) {
        if (ops[i].kind != EditOp::Kind::kRemoveTableRowsAt) continue;
        const core::objects::EditOp core_op = ToCore(ops[i]);
        OpOutcome& o = (*outcomes)[i];
        const auto reject = [&](std::uint64_t h, std::string why) {
            o.status = OpOutcome::Status::kRejected;
            o.applied = false;
            o.handle = h;
            o.reason = std::move(why);
            if (failure.empty()) {
                failure = "操作单被拒（第 " + std::to_string(o.index + 1) + " 枚 " +
                          o.op_name + "：" + o.reason + "）；整单未落盘";
            }
        };
        const std::uint64_t h = core_op.target;
        const int at = core_op.table_at;
        const int count = core_op.table_count;

        if (pending_delete.count(h) != 0) {
            reject(h, "delete 与同柄删行刀逐帧互斥（须分单）");
            continue;
        }
        if (value_edit_handles.count(h) != 0) {
            reject(h, "删行刀与同柄值级刀（setTableCell/transformEntity 等）逐帧互斥（须分单）");
            continue;
        }
        if (layer_edit_handles.count(h) != 0) {
            reject(h, "删行刀与同柄层刀逐帧互斥（须分单）");
            continue;
        }
        if (shrink_targets.count(h) != 0) {
            reject(h, "同柄已有 setTableRowCount（行数刀与删行刀逐帧互斥，须分单）");
            continue;
        }
        if (already.count(h) != 0) {
            reject(h, "同柄已有整帧刀（transplantTable/addTableClone/setTableRowCount/"
                      "removeTableRowsAt）登记 ⇒ 逐帧互斥（须分单）");
            continue;
        }

        std::vector<std::uint8_t> frame;
        if (!SliceTableFrame(objects, by_handle, h, &frame)) {
            reject(h, "句柄 " + Hex64(h) + " 不在本图对象流");
            continue;
        }
        const core::Table* table = FindTable(doc, h);
        if (table == nullptr) {
            reject(h, "句柄 " + Hex64(h) + " 不是 ACAD_TABLE(530) 实体");
            continue;
        }

        const std::int64_t frame_start_bit =
            static_cast<std::int64_t>(by_handle.at(h).MsStart()) * 8;
        std::vector<std::uint8_t> built;
        std::string why;
        if (!core::objects::BuildTableRowsRemovedFrame(frame, version, *table, frame_start_bit,
                                                       at, count, &built, &why)) {
            reject(h, why);
            continue;
        }

        TableRowRemoveRecord rec;
        rec.table_handle = h;
        rec.orig_rows = table->Rows();
        rec.at = at;
        rec.count = count;
        rec.target_rows = table->Rows() - count;
        rec.cols = table->Columns();
        const auto& link = table->Companion();
        if (link.bound) {
            const core::TableContent* content = FindTableContent(doc, link.content_handle);
            if (content == nullptr) {
                reject(h, "伴生 531 " + Hex64(link.content_handle) + " 投影解不出"
                          " ⇒ 半面删行宁可不改");
                continue;
            }

            if (static_cast<int>(content->Columns().size()) != rec.cols ||
                static_cast<int>(content->Rows().size()) < rec.target_rows) {
                reject(h, "伴生 531 行列与 530 不配对（531 " +
                              std::to_string(content->Rows().size()) + "×" +
                              std::to_string(content->Columns().size()) + " vs 530 " +
                              std::to_string(rec.target_rows) + "×" +
                              std::to_string(rec.cols) + "）⇒ 半面删行宁可不改");
                continue;
            }
            rec.content_handle = link.content_handle;
            rec.geometry_handle = link.geometry_handle;
            if (!SliceTableFrame(objects, by_handle, link.content_handle, &rec.content_frame)) {
                reject(h, "伴生 531 帧 " + Hex64(link.content_handle) +
                              " 切不出 ⇒ 半面删行宁可不改");
                continue;
            }
            if (link.geometry_handle != 0 &&
                !SliceTableFrame(objects, by_handle, link.geometry_handle, &rec.geometry_frame)) {
                reject(h, "伴生 532 帧 " + Hex64(link.geometry_handle) +
                              " 切不出 ⇒ 半面删行宁可不改");
                continue;
            }
        }

        const auto& cells = table->Cells();
        const auto& heights = table->RowHeights();
        for (int r = 0; r < rec.orig_rows; ++r) {
            if (r >= at && r < at + count) continue;
            for (int c = 0; c < rec.cols; ++c) {
                const std::size_t idx = static_cast<std::size_t>(r) * rec.cols +
                                        static_cast<std::size_t>(c);
                if (idx < cells.size()) rec.kept_cell_texts.push_back(cells[idx].text);
            }
            if (r < static_cast<int>(heights.size())) {
                rec.kept_row_heights.push_back(heights[static_cast<std::size_t>(r)]);
            }
        }
        already.insert(h);
        remove_frames->emplace(h, std::move(built));
        o.handle = h;
        records->push_back(std::move(rec));
    }
    return failure;
}

std::string VerifyTableRowRemoveProduct(const core::Document& product_doc,
                                        const std::vector<std::uint8_t>& product_bytes,
                                        core::DwgVersion version,
                                        const std::vector<TableRowRemoveRecord>& records) {
    std::vector<std::uint8_t> objects;
    std::vector<std::uint8_t> handles;
    std::string why;
    if (!ParseTableSections(product_bytes, version, &objects, &handles, &why)) return why;
    std::vector<core::objects::ObjectFrame> frames;
    if (!WalkTableFrames(objects, handles, version, &frames, &why)) return why;
    const auto by_handle = IndexTableFrames(frames);
    std::vector<std::string> miss;
    for (const auto& rec : records) {
        const core::Table* table = FindTable(product_doc, rec.table_handle);
        if (table == nullptr) {
            miss.push_back(Hex64(rec.table_handle) + " 产物回读不到 530 表实体");
            continue;
        }

        if (table->Rows() != rec.target_rows || table->Columns() != rec.cols) {
            miss.push_back(Hex64(rec.table_handle) + " 产物 " +
                           std::to_string(table->Rows()) + "×" +
                           std::to_string(table->Columns()) + " ≠ 目标 " +
                           std::to_string(rec.target_rows) + "×" + std::to_string(rec.cols));
        }

        const auto& heights = table->RowHeights();
        if (heights.size() != rec.kept_row_heights.size()) {
            miss.push_back(Hex64(rec.table_handle) + " 产物行高枚数 " +
                           std::to_string(heights.size()) + " ≠ 期望 " +
                           std::to_string(rec.kept_row_heights.size()));
        } else {
            for (std::size_t r = 0; r < heights.size(); ++r) {
                if (heights[r] != rec.kept_row_heights[r]) {
                    miss.push_back(Hex64(rec.table_handle) + " 产物行高[" + std::to_string(r) +
                                   "] 不等期望");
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
                    miss.push_back(Hex64(rec.table_handle) + " 产物格 " + std::to_string(c) +
                                   " 正文不等于源幸存序");
                    break;
                }
            }
        }

        if (rec.content_handle != 0) {
            std::vector<std::uint8_t> got;
            if (!SliceTableFrame(objects, by_handle, rec.content_handle, &got)) {
                miss.push_back(Hex64(rec.content_handle) + " 产物丢伴生 531 帧");
            } else if (got != rec.content_frame) {
                miss.push_back(Hex64(rec.content_handle) + " 伴生 531 帧字节不恒等");
            }
        }
        if (rec.geometry_handle != 0) {
            std::vector<std::uint8_t> got;
            if (!SliceTableFrame(objects, by_handle, rec.geometry_handle, &got)) {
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
