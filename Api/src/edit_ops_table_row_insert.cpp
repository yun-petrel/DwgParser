#include "edit_ops_table_row_insert.hpp"

#include <utility>

#include "dwg/core/objects/table_companion_codec.hpp"
#include "dwg/core/objects/table_row_grow.hpp"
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

std::string PlanTableRowInserts(
    const core::Document& doc, const std::vector<std::uint8_t>& objects,
    const std::vector<core::objects::ObjectFrame>& frames, core::DwgVersion version,
    const std::vector<EditOp>& ops, const std::set<std::uint64_t>& value_edit_handles,
    const std::set<std::uint64_t>& pending_delete,
    const std::set<std::uint64_t>& layer_edit_handles,
    const std::set<std::uint64_t>& already_frame_knives,
    std::vector<OpOutcome>* outcomes,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* insert_frames,
    std::vector<TableRowInsertRecord>* records) {

    std::set<std::uint64_t> other_row_knives;
    for (const auto& op : ops) {
        if (op.kind == EditOp::Kind::kSetTableRowCount ||
            op.kind == EditOp::Kind::kRemoveTableRowsAt) {
            other_row_knives.insert(op.target);
        }
    }
    const auto by_handle = IndexTableFrames(frames);
    std::set<std::uint64_t> already = already_frame_knives;
    std::string failure;
    for (std::size_t i = 0; i < ops.size(); ++i) {
        if (ops[i].kind != EditOp::Kind::kAddTableEmptyRows) continue;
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
            reject(h, "delete 与同柄加行刀逐帧互斥（须分单）");
            continue;
        }
        if (value_edit_handles.count(h) != 0) {
            reject(h, "加行刀与同柄值级刀（setTableCell/transformEntity 等）逐帧互斥（须分单）");
            continue;
        }
        if (layer_edit_handles.count(h) != 0) {
            reject(h, "加行刀与同柄层刀逐帧互斥（须分单）");
            continue;
        }
        if (other_row_knives.count(h) != 0) {
            reject(h, "同柄已有 setTableRowCount/removeTableRowsAt（行刀互斥，须分单）");
            continue;
        }
        if (already.count(h) != 0) {
            reject(h, "同柄已有整帧刀（transplantTable/addTableClone/行数刀/删行刀/"
                      "本刀）登记 ⇒ 逐帧互斥（须分单）");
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

        const int at = core_op.table_at < 0 ? table->Rows() : core_op.table_at;
        const int count = core_op.table_count;

        const std::int64_t frame_start_bit =
            static_cast<std::int64_t>(by_handle.at(h).MsStart()) * 8;
        core::objects::TableRowInsertPlan plan;
        std::vector<std::uint8_t> built;
        std::string why;
        if (!core::objects::PlanTableRowInsert(frame, version, *table, frame_start_bit,
                                               at, count, &plan, &why)) {
            reject(h, why);
            continue;
        }
        if (!core::objects::BuildGrownTableFrame(frame, version, *table, frame_start_bit,
                                                 at, count, &built, &why)) {
            reject(h, why);
            continue;
        }

        TableRowInsertRecord rec;
        rec.table_handle = h;
        rec.orig_rows = table->Rows();
        rec.at = at;
        rec.count = count;
        rec.target_rows = table->Rows() + count;
        rec.cols = table->Columns();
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
                              " 切不出 ⇒ 加行改面不完整，宁可不改");
                continue;
            }

            std::vector<std::uint8_t> spliced_531;
            std::string splice_why;
            if (!core::objects::SpliceTableContentRowGrow(
                    objects, by_handle.at(link.content_handle).MsStart(),
                    static_cast<std::uint64_t>(by_handle.at(link.content_handle).BodyEnd()) + 2,
                    version, at, count, &spliced_531, &splice_why)) {
                reject(h, "伴生 531 涨行失败：" + splice_why + " ⇒ 宁可不改");
                continue;
            }
            rec.content_frame = std::move(spliced_531);
            if (link.geometry_handle != 0 &&
                !SliceTableFrame(objects, by_handle, link.geometry_handle, &rec.geometry_frame)) {
                reject(h, "伴生 532 帧 " + Hex64x(link.geometry_handle) +
                              " 切不出 ⇒ 加行改面不完整，宁可不改");
                continue;
            }
        }

        const auto& cells = table->Cells();
        const auto& heights = table->RowHeights();
        const std::size_t insert_cell_pos =
            static_cast<std::size_t>(at) * static_cast<std::size_t>(rec.cols);
        rec.expected_cell_texts.reserve(cells.size() +
                                        static_cast<std::size_t>(count) * rec.cols);
        for (std::size_t c = 0; c < cells.size(); ++c) {
            if (c == insert_cell_pos) {
                for (int k = 0; k < count * rec.cols; ++k) rec.expected_cell_texts.emplace_back();
            }
            rec.expected_cell_texts.push_back(cells[c].text);
        }
        if (insert_cell_pos == cells.size()) {
            for (int k = 0; k < count * rec.cols; ++k) rec.expected_cell_texts.emplace_back();
        }
        const double h0 = heights.empty()
                              ? 0.0
                              : heights[static_cast<std::size_t>(
                                    at < rec.orig_rows ? at : rec.orig_rows - 1)];
        rec.expected_row_heights.reserve(heights.size() + static_cast<std::size_t>(count));
        for (std::size_t r = 0; r < heights.size(); ++r) {
            if (r == static_cast<std::size_t>(at)) {
                for (int k = 0; k < count; ++k) rec.expected_row_heights.push_back(h0);
            }
            rec.expected_row_heights.push_back(heights[r]);
        }
        if (static_cast<std::size_t>(at) >= heights.size()) {
            for (int k = 0; k < count; ++k) rec.expected_row_heights.push_back(h0);
        }
        already.insert(h);
        insert_frames->emplace(h, std::move(built));
        o.handle = h;
        records->push_back(std::move(rec));
    }
    return failure;
}

std::string VerifyTableRowInsertProduct(const core::Document& product_doc,
                                        const std::vector<std::uint8_t>& product_bytes,
                                        core::DwgVersion version,
                                        const std::vector<TableRowInsertRecord>& records) {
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

        if (table->Rows() != rec.target_rows || table->Columns() != rec.cols) {
            miss.push_back(Hex64x(rec.table_handle) + " 产物 " +
                           std::to_string(table->Rows()) + "×" +
                           std::to_string(table->Columns()) + " ≠ 目标 " +
                           std::to_string(rec.target_rows) + "×" + std::to_string(rec.cols));
        }

        const auto& heights = table->RowHeights();
        if (heights.size() != rec.expected_row_heights.size()) {
            miss.push_back(Hex64x(rec.table_handle) + " 产物行高枚数 " +
                           std::to_string(heights.size()) + " ≠ 期望 " +
                           std::to_string(rec.expected_row_heights.size()));
        } else {
            for (std::size_t r = 0; r < heights.size(); ++r) {
                if (heights[r] != rec.expected_row_heights[r]) {
                    miss.push_back(Hex64x(rec.table_handle) + " 产物行高[" + std::to_string(r) +
                                   "] 不等期望");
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
            std::vector<std::int32_t> exp_h(cells.size());
            std::vector<std::int32_t> exp_w(cells.size());
            std::vector<std::uint8_t> exp_cov(cells.size());
            for (std::size_t c = 0; c < rec.source_merge.size(); ++c) {
                const auto& s = rec.source_merge[c];
                exp_h[c] = s[2];
                exp_w[c] = s[1];
                exp_cov[c] = s[0] != 0 ? 1 : 0;
            }
            for (const auto& a : rec.source_anchors) {
                exp_h[a.cell] = a.new_height;
            }

            std::vector<std::int32_t> nh;
            std::vector<std::int32_t> nw;
            std::vector<std::uint8_t> ncov;
            const std::size_t ip =
                static_cast<std::size_t>(rec.at) * static_cast<std::size_t>(rec.cols);
            for (std::size_t c = 0; c < cells.size(); ++c) {
                if (c == ip) {
                    for (int k = 0; k < rec.count * rec.cols; ++k) {
                        nh.push_back(1);
                        nw.push_back(1);
                        ncov.push_back(0);
                    }
                }
                nh.push_back(exp_h[c]);
                nw.push_back(exp_w[c]);
                ncov.push_back(exp_cov[c]);
            }
            for (int k = 0; k < rec.count * rec.cols; ++k) {
                nh.push_back(1);
                nw.push_back(1);
                ncov.push_back(0);
            }

            for (const auto& a : rec.source_anchors) {
                const std::size_t dst = a.cell + static_cast<std::size_t>(rec.count) *
                                                       (a.row >= rec.at ? 0 : rec.cols);
                const int r0 = a.row + (a.row >= rec.at ? rec.count : 0);
                for (int rr = r0; rr < r0 + a.new_height && rr < rec.target_rows; ++rr) {
                    for (int cc = a.col; cc < a.col + a.width && cc < rec.cols; ++cc) {
                        const std::size_t idx = static_cast<std::size_t>(rr) *
                                                    static_cast<std::size_t>(rec.cols) +
                                                static_cast<std::size_t>(cc);
                        if (idx < ncov.size() && idx != dst) ncov[idx] = 1;
                    }
                }
                if (dst < nh.size()) {
                    nh[dst] = a.new_height;
                    nw[dst] = a.width;
                    ncov[dst] = 0;
                }
            }
            for (std::size_t c = 0; c < cells.size() && c < nh.size(); ++c) {
                if (cells[c].is_merged_value != (ncov[c] != 0) ||
                    cells[c].merged_height != nh[c] || cells[c].merged_width != nw[c]) {
                    miss.push_back(Hex64x(rec.table_handle) + " 产物格 " + std::to_string(c) +
                                   " 合并态（merged=" +
                                   std::to_string(cells[c].is_merged_value ? 1 : 0) + "/" +
                                   std::to_string(cells[c].merged_width) + "×" +
                                   std::to_string(cells[c].merged_height) + "）≠ 期望（" +
                                   std::to_string(ncov[c]) + "/" + std::to_string(nw[c]) +
                                   "×" + std::to_string(nh[c]) + "）");
                    break;
                }
            }
        }

        if (rec.content_handle != 0) {
            std::vector<std::uint8_t> got;
            if (!SliceTableFrame(objects, by_handle, rec.content_handle, &got)) {
                miss.push_back(Hex64x(rec.content_handle) + " 产物丢伴生 531 帧");
            } else if (got != rec.content_frame) {
                miss.push_back(Hex64x(rec.content_handle) + " 伴生 531 帧 ≠ 涨行期待帧");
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
