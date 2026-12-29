#include "edit_ops_table_column_insert.hpp"

#include <utility>

#include "dwg/core/objects/table_column_grow.hpp"
#include "edit_ops_apply_internal.hpp"
#include "edit_ops_table_shared.hpp"

namespace dwg::api::edit_ops_detail {
namespace {

namespace core = dwg::core;

std::string Hex64x(std::uint64_t v) {
    static const char* kD = "0123456789ABCDEF";
    std::string s;
    do {
        s.insert(s.begin(), kD[v & 0xF]);
        v >>= 4;
    } while (v != 0);
    return "0x" + s;
}

}

std::string PlanTableColumnInserts(
    const core::Document& doc, const std::vector<std::uint8_t>& objects,
    const std::vector<core::objects::ObjectFrame>& frames, core::DwgVersion version,
    const std::vector<EditOp>& ops, const std::set<std::uint64_t>& value_edit_handles,
    const std::set<std::uint64_t>& pending_delete,
    const std::set<std::uint64_t>& layer_edit_handles,
    const std::set<std::uint64_t>& already_frame_knives,
    std::vector<OpOutcome>* outcomes,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* insert_frames,
    std::vector<TableColumnInsertRecord>* records) {

    std::set<std::uint64_t> other_table_knives;
    for (const auto& op : ops) {
        if (op.kind == EditOp::Kind::kSetTableRowCount ||
            op.kind == EditOp::Kind::kRemoveTableRowsAt ||
            op.kind == EditOp::Kind::kAddTableEmptyRows) {
            other_table_knives.insert(op.target);
        }
    }
    const auto by_handle = IndexTableFrames(frames);
    std::set<std::uint64_t> already = already_frame_knives;
    std::string failure;
    for (std::size_t i = 0; i < ops.size(); ++i) {
        if (ops[i].kind != EditOp::Kind::kAddTableEmptyColumns) continue;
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

        if (pending_delete.count(h) != 0) {
            reject(h, "delete 与同柄加列刀逐帧互斥（须分单）");
            continue;
        }
        if (value_edit_handles.count(h) != 0) {
            reject(h, "加列刀与同柄值级刀（setTableCell/transformEntity 等）逐帧互斥（须分单）");
            continue;
        }
        if (layer_edit_handles.count(h) != 0) {
            reject(h, "加列刀与同柄层刀逐帧互斥（须分单）");
            continue;
        }
        if (other_table_knives.count(h) != 0) {
            reject(h, "同柄已有 setTableRowCount/removeTableRowsAt/addTableEmptyRows"
                      "（表格结构刀互斥，须分单）");
            continue;
        }
        if (already.count(h) != 0) {
            reject(h, "同柄已有整帧刀（transplantTable/addTableClone/表格结构刀/本刀）"
                      "登记 ⇒ 逐帧互斥（须分单）");
            continue;
        }

        std::vector<std::uint8_t> frame;
        if (!SliceTableFrame(objects, by_handle, h, &frame)) {
            reject(h, "句柄 " + Hex64x(h) + " 不在本图对象流");
            continue;
        }
        const core::Table* table = FindTable(doc, h);
        if (table == nullptr) {
            reject(h, "句柄 " + Hex64x(h) + " 不是 ACAD_TABLE(530) 实体");
            continue;
        }

        const int at = core_op.table_at < 0 ? table->Columns() : core_op.table_at;
        const int count = core_op.table_count;

        const std::int64_t frame_start_bit =
            static_cast<std::int64_t>(by_handle.at(h).MsStart()) * 8;
        core::objects::TableColumnInsertPlan plan;
        std::vector<std::uint8_t> built;
        std::string why;
        if (!core::objects::PlanTableColumnInsert(frame, version, *table, frame_start_bit,
                                                  at, count, &plan, &why)) {
            reject(h, why);
            continue;
        }
        if (!core::objects::BuildGrownTableColumnsFrame(frame, version, *table,
                                                        frame_start_bit, at, count, &built,
                                                        &why)) {
            reject(h, why);
            continue;
        }

        TableColumnInsertRecord rec;
        rec.table_handle = h;
        rec.orig_cols = table->Columns();
        rec.at = at;
        rec.count = count;
        rec.target_cols = table->Columns() + count;
        rec.rows = table->Rows();
        for (const auto& c : table->Cells()) {
            rec.source_merge.push_back({c.is_merged_value ? 1 : 0, c.merged_width,
                                        c.merged_height});
        }
        rec.source_anchors = std::move(plan.anchors);
        const auto& link = table->Companion();
        if (link.bound) {
            rec.content_handle = link.content_handle;
            rec.geometry_handle = link.geometry_handle;
            if (!SliceTableFrame(objects, by_handle, link.content_handle, &rec.content_frame)) {
                reject(h, "伴生 531 帧 " + Hex64x(link.content_handle) +
                              " 切不出 ⇒ 加列改面不完整，宁可不改");
                continue;
            }
            if (link.geometry_handle != 0 &&
                !SliceTableFrame(objects, by_handle, link.geometry_handle, &rec.geometry_frame)) {
                reject(h, "伴生 532 帧 " + Hex64x(link.geometry_handle) +
                              " 切不出 ⇒ 加列改面不完整，宁可不改");
                continue;
            }
        }

        const auto& widths = table->ColWidths();
        const double w0 = widths.empty()
                              ? 0.0
                              : widths[static_cast<std::size_t>(
                                    at < rec.orig_cols ? at : rec.orig_cols - 1)];
        rec.expected_col_widths.reserve(widths.size() + static_cast<std::size_t>(count));
        for (std::size_t c = 0; c < widths.size(); ++c) {
            if (c == static_cast<std::size_t>(at)) {
                for (int k = 0; k < count; ++k) rec.expected_col_widths.push_back(w0);
            }
            rec.expected_col_widths.push_back(widths[c]);
        }
        if (static_cast<std::size_t>(at) >= widths.size()) {
            for (int k = 0; k < count; ++k) rec.expected_col_widths.push_back(w0);
        }
        const auto& cells = table->Cells();
        rec.expected_cell_texts.reserve(cells.size() + static_cast<std::size_t>(count) *
                                                          rec.rows);
        for (int r = 0; r < rec.rows; ++r) {
            const std::size_t base = static_cast<std::size_t>(r) * rec.orig_cols;
            for (std::size_t c = base; c < base + static_cast<std::size_t>(at); ++c) {
                rec.expected_cell_texts.push_back(cells[c].text);
            }
            for (int k = 0; k < count; ++k) rec.expected_cell_texts.emplace_back();
            for (std::size_t c = base + static_cast<std::size_t>(at);
                 c < base + static_cast<std::size_t>(rec.orig_cols); ++c) {
                rec.expected_cell_texts.push_back(cells[c].text);
            }
        }
        already.insert(h);
        insert_frames->emplace(h, std::move(built));
        o.handle = h;
        records->push_back(std::move(rec));
    }
    return failure;
}

std::string VerifyTableColumnInsertProduct(
    const core::Document& product_doc, const std::vector<std::uint8_t>& product_bytes,
    core::DwgVersion version, const std::vector<TableColumnInsertRecord>& records) {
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
            miss.push_back(Hex64x(rec.table_handle) + " 产物回读不到 530 表实体");
            continue;
        }

        if (table->Columns() != rec.target_cols || table->Rows() != rec.rows) {
            miss.push_back(Hex64x(rec.table_handle) + " 产物 " +
                           std::to_string(table->Rows()) + "×" +
                           std::to_string(table->Columns()) + " ≠ 目标 " +
                           std::to_string(rec.rows) + "×" + std::to_string(rec.target_cols));
        }

        const auto& widths = table->ColWidths();
        if (widths.size() != rec.expected_col_widths.size()) {
            miss.push_back(Hex64x(rec.table_handle) + " 产物列宽枚数 " +
                           std::to_string(widths.size()) + " ≠ 期望 " +
                           std::to_string(rec.expected_col_widths.size()));
        } else {
            for (std::size_t c = 0; c < widths.size(); ++c) {
                if (widths[c] != rec.expected_col_widths[c]) {
                    miss.push_back(Hex64x(rec.table_handle) + " 产物列宽[" +
                                   std::to_string(c) + "] 不等期望");
                    break;
                }
            }
        }

        const auto& cells = table->Cells();
        if (cells.size() != rec.expected_cell_texts.size()) {
            miss.push_back(Hex64x(rec.table_handle) + " 产物格数 " +
                           std::to_string(cells.size()) + " ≠ 期望 " +
                           std::to_string(rec.expected_cell_texts.size()));
        } else {
            for (std::size_t c = 0; c < cells.size(); ++c) {
                if (cells[c].text != rec.expected_cell_texts[c]) {
                    miss.push_back(Hex64x(rec.table_handle) + " 产物格 " + std::to_string(c) +
                                   " 正文不等于期望");
                    break;
                }
            }
        }

        {
            const std::size_t total =
                static_cast<std::size_t>(rec.rows) * static_cast<std::size_t>(rec.target_cols);

            std::vector<std::int32_t> exp_h(total, 1);
            std::vector<std::int32_t> exp_w(total, 1);
            std::vector<std::uint8_t> exp_cov(total, 0);
            for (int r = 0; r < rec.rows; ++r) {
                for (int c = 0; c < rec.orig_cols; ++c) {
                    const std::size_t src = static_cast<std::size_t>(r) * rec.orig_cols + c;
                    const std::size_t dst = static_cast<std::size_t>(r) *
                                                static_cast<std::size_t>(rec.target_cols) +
                                            static_cast<std::size_t>(c + (c >= rec.at ? rec.count : 0));
                    exp_h[dst] = rec.source_merge[src][2];
                    exp_w[dst] = rec.source_merge[src][1];
                    exp_cov[dst] = rec.source_merge[src][0] != 0 ? 1 : 0;
                }
            }

            for (const auto& a : rec.source_anchors) {
                const int c0 = a.col + (a.col >= rec.at ? rec.count : 0);
                for (int rr = a.row; rr < a.row + a.height && rr < rec.rows; ++rr) {
                    for (int cc = c0; cc < c0 + a.new_width && cc < rec.target_cols; ++cc) {
                        const std::size_t idx = static_cast<std::size_t>(rr) *
                                                    static_cast<std::size_t>(rec.target_cols) +
                                                static_cast<std::size_t>(cc);
                        if (idx != static_cast<std::size_t>(a.row) *
                                                       static_cast<std::size_t>(rec.target_cols) +
                                                   static_cast<std::size_t>(c0))
                            exp_cov[idx] = 1;
                    }
                }
                const std::size_t dst = static_cast<std::size_t>(a.row) *
                                            static_cast<std::size_t>(rec.target_cols) +
                                        static_cast<std::size_t>(c0);
                exp_w[dst] = a.new_width;
                exp_cov[dst] = 0;
            }
            for (std::size_t c = 0; c < cells.size() && c < total; ++c) {
                if (cells[c].is_merged_value != (exp_cov[c] != 0) ||
                    cells[c].merged_width != exp_w[c] || cells[c].merged_height != exp_h[c]) {
                    miss.push_back(Hex64x(rec.table_handle) + " 产物格 " + std::to_string(c) +
                                   " 合并态（merged=" +
                                   std::to_string(cells[c].is_merged_value ? 1 : 0) + "/" +
                                   std::to_string(cells[c].merged_width) + "×" +
                                   std::to_string(cells[c].merged_height) + "）≠ 期望（" +
                                   std::to_string(exp_cov[c]) + "/" + std::to_string(exp_w[c]) +
                                   "×" + std::to_string(exp_h[c]) + "）");
                    break;
                }
            }
        }

        if (rec.content_handle != 0) {
            std::vector<std::uint8_t> got;
            if (!SliceTableFrame(objects, by_handle, rec.content_handle, &got)) {
                miss.push_back(Hex64x(rec.content_handle) + " 产物丢伴生 531 帧");
            } else if (got != rec.content_frame) {
                miss.push_back(Hex64x(rec.content_handle) + " 伴生 531 帧字节不恒等");
            }
        }
        if (rec.geometry_handle != 0) {
            std::vector<std::uint8_t> got;
            if (!SliceTableFrame(objects, by_handle, rec.geometry_handle, &got)) {
                miss.push_back(Hex64x(rec.geometry_handle) + " 产物丢伴生 532 帧");
            } else if (got != rec.geometry_frame) {
                miss.push_back(Hex64x(rec.geometry_handle) + " 伴生 532 帧字节不恒等");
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
