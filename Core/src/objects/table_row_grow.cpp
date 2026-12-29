#include "dwg/core/objects/table_row_grow.hpp"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/model/entities/table.hpp"
#include "dwg/core/objects/object_frame_rekey.hpp"
#include "table_stream_util.hpp"

namespace dwg::core::objects {
namespace {

using io::BitReader;
using io::BitWriter;
using table_bit::BdWidth;
using table_bit::RawRef;
using table_bit::WalkStreamRefs;

std::string Hex64(std::uint64_t v) {
    static const char* kD = "0123456789ABCDEF";
    std::string s;
    do {
        s.insert(s.begin(), kD[v & 0xF]);
        v >>= 4;
    } while (v != 0);
    return s;
}

std::vector<std::uint8_t> EmptyCellBits(bool covered, std::int64_t* bit_len) {
    io::BitWriter w;
    w.WriteBS(1);
    w.WriteRC(0);
    w.WriteB(covered);
    w.WriteB(false);
    w.WriteBL(1);
    w.WriteBL(1);
    w.WriteBD(0.0);
    w.WriteBS(0);
    w.WriteB(false);
    *bit_len = w.BitPosition();
    return w.Take();
}

}

bool PlanTableRowInsert(std::span<const std::uint8_t> frame, DwgVersion version,
                        const Table& model, std::int64_t frame_start_bit, int at, int count,
                        TableRowInsertPlan* plan, std::string* why) {
    *why = "";
    if (version != DwgVersion::kAc1015 && version != DwgVersion::kAc1018) {
        *why = "射程外：加行手术现服务 pre-R2007 薄形（AC1015/AC1018）同版本另存，"
               "本文件版本不在射程（AC1021+ 的整帧重发机器未移植，宁拒不写）";
        return false;
    }
    if (count < 1) {
        *why = "射程外：增加行数 " + std::to_string(count) + " 非法（须 ≥1）";
        return false;
    }
    const int orig_rows = model.Rows();
    const int cols = model.Columns();
    if (orig_rows < 1 || cols < 1) {
        *why = "射程外：源表行列未闭合（" + std::to_string(orig_rows) + "×" +
               std::to_string(cols) + "）⇒ 行数无法定位";
        return false;
    }
    if (at < 0) at = orig_rows;
    if (at > orig_rows) {
        *why = "射程外：插入位置 " + std::to_string(at) + " 越界（须落在 [0, " +
               std::to_string(orig_rows) + "]）";
        return false;
    }
    const std::int64_t target = static_cast<std::int64_t>(orig_rows) + count;
    if (target > 5000) {
        *why = "射程外：目标行数 " + std::to_string(target) + " 越过上限 5000";
        return false;
    }
    const auto& cell_bits = model.CellStartBits();
    const auto& cells = model.Cells();
    if (cells.size() != static_cast<std::size_t>(orig_rows) * cols ||
        cell_bits.size() != cells.size() || model.CellsEndBit() < 0 || model.RowsBlBit() < 0 ||
        model.RowHeightsBit() < 0 || model.CellsBit() < 0 || model.HandleAxisBit() < 0 ||
        model.HandleStreamBit() < 0) {
        *why = "射程外：530 表体捕获缺失（cells 段未闭合）⇒ 行数无法定位";
        return false;
    }
    if (frame_start_bit < 0 || frame_start_bit % 8 != 0) {
        *why = "帧首绝对位不合（" + std::to_string(frame_start_bit) + "）";
        return false;
    }
    if (frame.size() < 8) {
        *why = "帧短于最小对象帧";
        return false;
    }

    const auto rel = [frame_start_bit](std::int64_t abs_bit) -> std::int64_t {
        return abs_bit - frame_start_bit;
    };

    BitReader br(frame);
    const std::uint32_t ms = br.ReadMS();
    const std::int64_t ms_end_bit = br.BitPosition();
    const int ms_bytes = static_cast<int>(ms_end_bit / 8);
    if (ms == 0 || ms_end_bit % 8 != 0 || ms_bytes > 2) {
        *why = "射程外：MS 帧长解不出或为 4 字节转义形（加行后帧变长，2 字节形"
               "按现帧推断）";
        return false;
    }
    const std::int64_t end_bit = static_cast<std::int64_t>(frame.size() - 2) * 8;
    br.SeekBits(ms_end_bit);
    (void)br.ReadBS();
    const std::int64_t rl_bit = br.BitPosition();
    const std::uint32_t rl = br.ReadRL();
    const std::int64_t stream_bit = ms_end_bit + static_cast<std::int64_t>(rl);
    if (rl == 0 || stream_bit <= br.BitPosition() || stream_bit > end_bit) {
        *why = "RL bitsize 形不合（rl=" + std::to_string(rl) + "）⇒ 句柄流起点越界";
        return false;
    }

    const std::int64_t rows_bl_bit = rel(model.RowsBlBit());
    const std::int64_t heights_bit = rel(model.RowHeightsBit());
    const std::int64_t cells_bit = rel(model.CellsBit());
    const std::int64_t cells_end = rel(model.CellsEndBit());
    const std::int64_t axis_bit = rel(model.HandleAxisBit());
    const std::int64_t model_stream_bit = rel(model.HandleStreamBit());
    if (rows_bl_bit <= ms_end_bit || heights_bit <= rows_bl_bit || cells_bit < heights_bit ||
        cells_end <= cells_bit || cells_end > stream_bit || model_stream_bit != stream_bit ||
        axis_bit < stream_bit || axis_bit >= end_bit) {
        *why = "读侧锚与本帧不自洽（rows_bl@" + std::to_string(rows_bl_bit) + " heights@" +
               std::to_string(heights_bit) + " cells@" + std::to_string(cells_bit) + " end@" +
               std::to_string(cells_end) + " stream@" + std::to_string(model_stream_bit) + "）";
        return false;
    }

    br.SeekBits(rows_bl_bit);
    std::int32_t rows_value = 0;
    std::int64_t rows_bl_end = 0;
    try {
        rows_value = br.ReadBL();
        rows_bl_end = br.BitPosition();
    } catch (const io::BitStreamError&) {
        *why = "rows BL 复读失步（解不开）";
        return false;
    }
    if (rows_value != orig_rows) {
        *why = "rows BL 复读失步（值 " + std::to_string(rows_value) + " ≠ 模型行数 " +
               std::to_string(orig_rows) + "）";
        return false;
    }

    const int ref_idx = at < orig_rows ? at : orig_rows - 1;
    br.SeekBits(heights_bit);
    std::int64_t heights_at = cells_bit;
    std::int64_t ref_start = -1;
    std::int64_t ref_end = -1;
    try {
        for (int i = 0; i < orig_rows; ++i) {
            const std::int64_t start = br.BitPosition();
            (void)BdWidth(br);
            if (i == at) heights_at = start;
            if (i == ref_idx) {
                ref_start = start;
                ref_end = br.BitPosition();
            }
        }
    } catch (const io::BitStreamError&) {
        *why = "行高向量走查失步";
        return false;
    }
    if (br.BitPosition() != cells_bit || ref_start < 0 || ref_end <= ref_start) {
        *why = "行高向量走查终点 ≠ cells 锚（" + std::to_string(br.BitPosition()) + " vs " +
               std::to_string(cells_bit) + "）";
        return false;
    }

    std::vector<TableRowAnchorExtend> anchors;
    for (std::size_t i = 0; i < cells.size(); ++i) {
        const auto& c = cells[i];
        if (c.is_merged_value || c.merged_height <= 1) continue;
        const int r = static_cast<int>(i / cols);
        if (r >= orig_rows) break;
        if (!(r < at && at <= r + c.merged_height - 1)) continue;
        if (c.merged_height_bit < 0) {
            *why = "射程外：合并锚格（行 " + std::to_string(r) + "）缺 merged_height 位锚 "
                   "⇒ 跨度扩展无法定位，宁拒不写";
            return false;
        }
        BitReader cr(frame);
        cr.SeekBits(rel(c.merged_height_bit));
        const std::int64_t mh_start = rel(c.merged_height_bit);
        std::int32_t mh_value = 0;
        std::int64_t mh_end = 0;
        try {
            mh_value = static_cast<std::int32_t>(cr.ReadBL());
            mh_end = cr.BitPosition();
        } catch (const io::BitStreamError&) {
            *why = "合并锚格（行 " + std::to_string(r) + "）merged_height BL 复读失步";
            return false;
        }
        if (mh_value != c.merged_height) {
            *why = "合并锚格（行 " + std::to_string(r) + "）merged_height 复读失步（值 " +
                   std::to_string(mh_value) + " ≠ 模型 " + std::to_string(c.merged_height) +
                   "）";
            return false;
        }
        TableRowAnchorExtend a;
        a.cell = i;
        a.mh_bit = mh_start;
        a.mh_end = mh_end;
        a.new_height = c.merged_height + count;
        a.row = r;
        a.col = static_cast<int>(i % cols);
        a.width = c.merged_width > 1 ? c.merged_width : 1;
        a.height = c.merged_height;
        anchors.push_back(std::move(a));
    }

    const std::int64_t cells_insert =
        at == orig_rows ? cells_end : rel(cell_bits[static_cast<std::size_t>(at) * cols]);

    std::vector<RawRef> refs;
    if (!WalkStreamRefs(frame, axis_bit, end_bit, &refs, why)) return false;
    const std::size_t num_cells = cells.size();
    if (refs.size() < 2 + num_cells) {
        *why = "句柄流逐格段枚数不合（实到 " + std::to_string(refs.size()) + "，至少 " +
               std::to_string(2 + num_cells) + "）⇒ 轴形不在射程";
        return false;
    }
    std::size_t p = 2;
    std::int64_t grid_insert = -1;
    for (std::size_t i = 0; i < num_cells; ++i) {
        if (p >= refs.size()) {
            *why = "句柄流逐格段中途耗尽（格 " + std::to_string(i) + "）⇒ 轴形不在射程";
            return false;
        }
        const RawRef& r = refs[p];
        if (i == static_cast<std::size_t>(at) * cols) grid_insert = r.at;
        if (r.code != 5 || r.value != 0 || r.counter != 0) {
            *why = "既有格的句柄引用非 (5,0) 8 位形（格 " + std::to_string(i) + " code=" +
                   std::to_string(r.code) + "）⇒ 形不在射程";
            return false;
        }
        ++p;
        if (cells[i].has_text_style_slot) ++p;
    }

    const std::int64_t refs_end =
        refs.back().at + 8 + static_cast<std::int64_t>(refs.back().counter) * 8;

    if (at == orig_rows) grid_insert = refs_end;
    if (grid_insert < 0 || p != refs.size()) {
        *why = "句柄流逐格段枚数不合（走查 " + std::to_string(p) + "，实到 " +
               std::to_string(refs.size()) + "）⇒ 轴形不在射程";
        return false;
    }
    if (grid_insert <= axis_bit || grid_insert > refs_end || refs_end > end_bit) {
        *why = "逐格引用段插入界不合";
        return false;
    }

    plan->ms_end_bit = ms_end_bit;
    plan->rl_bit = rl_bit;
    plan->rows_bl_bit = rows_bl_bit;
    plan->rows_bl_end = rows_bl_end;
    plan->heights_bit = heights_bit;
    plan->heights_at = heights_at;
    plan->ref_start = ref_start;
    plan->ref_end = ref_end;
    plan->cells_bit = cells_bit;
    plan->cells_insert = cells_insert;
    plan->cells_end = cells_end;
    plan->stream_bit = stream_bit;
    plan->grid_bit = refs[2].at;
    plan->grid_insert = grid_insert;
    plan->refs_end = refs_end;
    plan->frame_end_bit = end_bit;
    plan->rl = rl;
    plan->ms = ms;
    plan->ms_bytes = ms_bytes;
    plan->orig_rows = orig_rows;
    plan->cols = cols;
    plan->at = at;
    plan->count = count;
    plan->target_rows = static_cast<int>(target);
    plan->anchors = std::move(anchors);
    return true;
}

bool BuildGrownTableFrame(std::span<const std::uint8_t> frame, DwgVersion version,
                          const Table& model, std::int64_t frame_start_bit, int at, int count,
                          std::vector<std::uint8_t>* out, std::string* why) {
    TableRowInsertPlan plan;
    if (!PlanTableRowInsert(frame, version, model, frame_start_bit, at, count, &plan, why)) {
        return false;
    }

    BitWriter bl_probe;
    bl_probe.WriteBL(static_cast<std::uint32_t>(plan.target_rows));
    const std::int64_t new_bl_bits = bl_probe.BitPosition();

    const std::int64_t ref_bits = plan.ref_end - plan.ref_start;
    std::int64_t plain_bits = 0;
    const auto plain_cell = EmptyCellBits(false, &plain_bits);
    std::int64_t covered_bits = 0;
    const auto covered_cell = EmptyCellBits(true, &covered_bits);

    std::vector<std::pair<std::int64_t, std::int64_t>> spans;
    spans.reserve(model.Cells().size());
    for (std::size_t i = 0; i < model.CellStartBits().size(); ++i) {
        const std::int64_t s = model.CellStartBits()[i] - frame_start_bit;
        const std::int64_t e = i + 1 < model.CellStartBits().size()
                                   ? model.CellStartBits()[i + 1] - frame_start_bit
                                   : plan.cells_end;
        spans.emplace_back(s, e);
    }

    const auto new_cell_covered = [&](int row, int col) -> bool {
        for (const auto& a : plan.anchors) {
            if (row >= a.row && row < a.row + a.new_height && col >= a.col &&
                col < a.col + a.width)
                return true;
        }
        return false;
    };

    std::int64_t anchor_grow_bits = 0;
    for (const auto& a : plan.anchors) {
        BitWriter aw;
        aw.WriteBL(static_cast<std::uint32_t>(a.new_height));
        anchor_grow_bits += aw.BitPosition() - (a.mh_end - a.mh_bit);
    }
    const std::int64_t rl_new =
        (plan.rows_bl_bit - plan.ms_end_bit) + new_bl_bits +
        (plan.heights_bit - plan.rows_bl_end) +
        (plan.heights_at - plan.heights_bit) +
        count * ref_bits +
        (plan.cells_bit - plan.heights_at) +
        (plan.cells_insert - plan.cells_bit) +
        static_cast<std::int64_t>(count) * plan.cols * plain_bits +
        anchor_grow_bits +
        (plan.cells_end - plan.cells_insert) +
        (plan.stream_bit - plan.cells_end);
    const std::int64_t stream_len = (plan.grid_insert - plan.stream_bit) +
                                    static_cast<std::int64_t>(count) * plan.cols * 8 +
                                    (plan.refs_end - plan.grid_insert);
    if (rl_new <= 0 || stream_len <= 0) {
        *why = "加行后位账不合（rl=" + std::to_string(rl_new) + " stream=" +
               std::to_string(stream_len) + "）";
        return false;
    }
    const std::int64_t total_bits = rl_new + stream_len;
    const std::int64_t pad = (8 - total_bits % 8) % 8;
    const std::int64_t body_bytes = (total_bits + pad) / 8;
    if (body_bytes <= 0 || body_bytes >= 0x8000) {
        *why = "加行后帧体 " + std::to_string(body_bytes) + " B 越出 MS 单字节射程";
        return false;
    }

    BitWriter w;
    w.WriteMS(static_cast<std::uint32_t>(body_bytes));
    w.CopyBitsFrom(frame, plan.ms_end_bit, plan.rl_bit - plan.ms_end_bit);
    w.WriteRL(static_cast<std::uint32_t>(rl_new));
    w.CopyBitsFrom(frame, plan.rl_bit + 32, plan.rows_bl_bit - (plan.rl_bit + 32));
    w.WriteBL(static_cast<std::uint32_t>(plan.target_rows));
    w.CopyBitsFrom(frame, plan.rows_bl_end, plan.heights_bit - plan.rows_bl_end);
    w.CopyBitsFrom(frame, plan.heights_bit, plan.heights_at - plan.heights_bit);
    for (int k = 0; k < count; ++k) {
        w.CopyBitsFrom(frame, plan.ref_start, ref_bits);
    }
    w.CopyBitsFrom(frame, plan.heights_at, plan.cells_bit - plan.heights_at);

    const std::size_t insert_idx = static_cast<std::size_t>(plan.at) * plan.cols;
    for (std::size_t i = 0; i < insert_idx; ++i) {
        const auto& span = spans[i];
        const auto ait = std::find_if(plan.anchors.begin(), plan.anchors.end(),
                                      [&](const TableRowAnchorExtend& a) {
                                          return a.cell == i;
                                      });
        if (ait == plan.anchors.end()) {
            w.CopyBitsFrom(frame, span.first, span.second - span.first);
            continue;
        }
        w.CopyBitsFrom(frame, span.first, ait->mh_bit - span.first);
        w.WriteBL(static_cast<std::uint32_t>(ait->new_height));
        w.CopyBitsFrom(frame, ait->mh_end, span.second - ait->mh_end);
    }
    for (int k = 0; k < count; ++k) {
        for (int c = 0; c < plan.cols; ++c) {
            const bool covered = new_cell_covered(plan.at + k, c);
            w.CopyBitsFrom(covered ? covered_cell : plain_cell, 0,
                           covered ? covered_bits : plain_bits);
        }
    }
    for (std::size_t i = insert_idx; i < spans.size(); ++i) {
        const auto& span = spans[i];
        w.CopyBitsFrom(frame, span.first, span.second - span.first);
    }
    w.CopyBitsFrom(frame, plan.cells_end, plan.stream_bit - plan.cells_end);
    w.CopyBitsFrom(frame, plan.stream_bit, plan.grid_insert - plan.stream_bit);
    for (int k = 0; k < count * plan.cols; ++k) {
        w.WriteRC(0x50);
    }
    w.CopyBitsFrom(frame, plan.grid_insert, plan.refs_end - plan.grid_insert);
    w.AlignByte();
    std::vector<std::uint8_t> body = w.Take();
    if (body.size() != static_cast<std::size_t>(plan.ms_bytes) +
                           static_cast<std::size_t>(body_bytes)) {
        *why = "位装配自相矛盾（出 " + std::to_string(body.size()) + " B，预算 " +
               std::to_string(plan.ms_bytes + body_bytes) + " B）⇒ 整刀放弃覆写";
        return false;
    }
    body.resize(body.size() + 2, 0);
    FinalizeFrameCrc(&body);
    *out = std::move(body);
    return true;
}

}
