#include "dwg/core/objects/table_column_grow.hpp"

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

bool PlanTableColumnInsert(std::span<const std::uint8_t> frame, DwgVersion version,
                           const Table& model, std::int64_t frame_start_bit, int at, int count,
                           TableColumnInsertPlan* plan, std::string* why) {
    *why = "";
    if (version != DwgVersion::kAc1015 && version != DwgVersion::kAc1018) {
        *why = "射程外：加列手术现服务 pre-R2007 薄形（AC1015/AC1018）同版本另存，"
               "本文件版本不在射程（AC1021+ 的整帧重发机器未移植，宁拒不写）";
        return false;
    }
    if (count < 1) {
        *why = "射程外：增加列数 " + std::to_string(count) + " 非法（须 ≥1）";
        return false;
    }
    const int orig_cols = model.Columns();
    const int orig_rows = model.Rows();
    if (orig_cols < 1 || orig_rows < 1) {
        *why = "射程外：源表行列未闭合（" + std::to_string(orig_rows) + "×" +
               std::to_string(orig_cols) + "）⇒ 列数无法定位";
        return false;
    }
    if (at < 0) at = orig_cols;
    if (at > orig_cols) {
        *why = "射程外：插入位置 " + std::to_string(at) + " 越界（须落在 [0, " +
               std::to_string(orig_cols) + "]）";
        return false;
    }
    const std::int64_t target = static_cast<std::int64_t>(orig_cols) + count;
    if (target > 5000) {
        *why = "射程外：目标列数 " + std::to_string(target) + " 越过上限 5000";
        return false;
    }
    const auto& cell_bits = model.CellStartBits();
    const auto& cells = model.Cells();
    if (cells.size() != static_cast<std::size_t>(orig_rows) * orig_cols ||
        cell_bits.size() != cells.size() || model.CellsEndBit() < 0 || model.ColsBlBit() < 0 ||
        model.RowsBlBit() < 0 || model.RowHeightsBit() < 0 || model.CellsBit() < 0 ||
        model.HandleAxisBit() < 0 || model.HandleStreamBit() < 0) {
        *why = "射程外：530 表体捕获缺失（cells 段/num_cols 锚未闭合）⇒ 列数无法定位";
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
        *why = "射程外：MS 帧长解不出或为 4 字节转义形";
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

    const std::int64_t cols_bl_bit = rel(model.ColsBlBit());
    const std::int64_t rows_bl_bit = rel(model.RowsBlBit());
    const std::int64_t heights_bit = rel(model.RowHeightsBit());
    const std::int64_t cells_bit = rel(model.CellsBit());
    const std::int64_t cells_end = rel(model.CellsEndBit());
    const std::int64_t axis_bit = rel(model.HandleAxisBit());
    const std::int64_t model_stream_bit = rel(model.HandleStreamBit());
    if (cols_bl_bit <= ms_end_bit || rows_bl_bit <= cols_bl_bit || heights_bit <= rows_bl_bit ||
        cells_bit < heights_bit || cells_end <= cells_bit || cells_end > stream_bit ||
        model_stream_bit != stream_bit || axis_bit < stream_bit || axis_bit >= end_bit) {
        *why = "读侧锚与本帧不自洽（cols_bl@" + std::to_string(cols_bl_bit) + " rows_bl@" +
               std::to_string(rows_bl_bit) + " heights@" + std::to_string(heights_bit) +
               " cells@" + std::to_string(cells_bit) + " end@" + std::to_string(cells_end) +
               " stream@" + std::to_string(model_stream_bit) + "）";
        return false;
    }

    br.SeekBits(cols_bl_bit);
    std::int32_t cols_value = 0;
    std::int64_t cols_bl_end = 0;
    std::int32_t rows_value = 0;
    std::int64_t rows_bl_end = 0;
    try {
        cols_value = br.ReadBL();
        cols_bl_end = br.BitPosition();
        rows_value = br.ReadBL();
        rows_bl_end = br.BitPosition();
    } catch (const io::BitStreamError&) {
        *why = "cols/rows BL 复读失步（解不开）";
        return false;
    }
    if (cols_value != orig_cols || rows_value != orig_rows) {
        *why = "cols/rows BL 复读失步（值 " + std::to_string(cols_value) + "×" +
               std::to_string(rows_value) + " ≠ 模型 " + std::to_string(orig_cols) + "×" +
               std::to_string(orig_rows) + "）";
        return false;
    }

    const int ref_idx = at < orig_cols ? at : orig_cols - 1;
    br.SeekBits(rows_bl_end);
    std::int64_t widths_at = heights_bit;
    std::int64_t ref_start = -1;
    std::int64_t ref_end = -1;
    try {
        for (int i = 0; i < orig_cols; ++i) {
            const std::int64_t start = br.BitPosition();
            (void)BdWidth(br);
            if (i == at) widths_at = start;
            if (i == ref_idx) {
                ref_start = start;
                ref_end = br.BitPosition();
            }
        }
    } catch (const io::BitStreamError&) {
        *why = "列宽向量走查失步";
        return false;
    }
    if (br.BitPosition() != heights_bit || ref_start < 0 || ref_end <= ref_start) {
        *why = "列宽向量走查终点 ≠ 行高锚（" + std::to_string(br.BitPosition()) + " vs " +
               std::to_string(heights_bit) + "）";
        return false;
    }

    std::vector<TableColumnAnchorExtend> anchors;
    for (std::size_t i = 0; i < cells.size(); ++i) {
        const auto& c = cells[i];
        if (c.is_merged_value || c.merged_width <= 1) continue;
        const int cc = static_cast<int>(i % orig_cols);
        if (!(cc < at && at <= cc + c.merged_width - 1)) continue;
        if (c.merged_width_bit < 0) {
            *why = "射程外：合并锚格（列 " + std::to_string(cc) + "）缺 merged_width 位锚 "
                   "⇒ 跨度扩展无法定位，宁拒不写";
            return false;
        }
        BitReader cr(frame);
        cr.SeekBits(rel(c.merged_width_bit));
        const std::int64_t mw_start = rel(c.merged_width_bit);
        std::int32_t mw_value = 0;
        std::int64_t mw_end = 0;
        try {
            mw_value = static_cast<std::int32_t>(cr.ReadBL());
            mw_end = cr.BitPosition();
        } catch (const io::BitStreamError&) {
            *why = "合并锚格（列 " + std::to_string(cc) + "）merged_width BL 复读失步";
            return false;
        }
        if (mw_value != c.merged_width) {
            *why = "合并锚格（列 " + std::to_string(cc) + "）merged_width 复读失步（值 " +
                   std::to_string(mw_value) + " ≠ 模型 " + std::to_string(c.merged_width) +
                   "）";
            return false;
        }
        TableColumnAnchorExtend a;
        a.cell = i;
        a.mw_bit = mw_start;
        a.mw_end = mw_end;
        a.new_width = c.merged_width + count;
        a.row = static_cast<int>(i / orig_cols);
        a.col = cc;
        a.width = c.merged_width;
        a.height = c.merged_height > 1 ? c.merged_height : 1;
        anchors.push_back(std::move(a));
    }

    std::vector<RawRef> refs;
    if (!WalkStreamRefs(frame, axis_bit, end_bit, &refs, why)) return false;
    const std::size_t num_cells = cells.size();
    if (refs.size() < 2 + num_cells) {
        *why = "句柄流逐格段枚数不合（实到 " + std::to_string(refs.size()) + "，至少 " +
               std::to_string(2 + num_cells) + "）⇒ 轴形不在射程";
        return false;
    }
    std::size_t p = 2;
    for (std::size_t i = 0; i < num_cells; ++i) {
        if (p >= refs.size()) {
            *why = "句柄流逐格段中途耗尽（格 " + std::to_string(i) + "）⇒ 轴形不在射程";
            return false;
        }
        if (refs[p].code != 5 || refs[p].value != 0 || refs[p].counter != 0) {
            *why = "既有格的句柄引用非 (5,0) 8 位形（格 " + std::to_string(i) + " code=" +
                   std::to_string(refs[p].code) + "）⇒ 形不在射程";
            return false;
        }
        ++p;
        if (cells[i].has_text_style_slot) ++p;
    }
    const std::int64_t refs_end =
        refs.back().at + 8 + static_cast<std::int64_t>(refs.back().counter) * 8;

    plan->ms_end_bit = ms_end_bit;
    plan->rl_bit = rl_bit;
    plan->cols_bl_bit = cols_bl_bit;
    plan->cols_bl_end = cols_bl_end;
    plan->rows_bl_bit = rows_bl_bit;
    plan->rows_bl_end = rows_bl_end;
    plan->widths_at = widths_at;
    plan->ref_start = ref_start;
    plan->ref_end = ref_end;
    plan->heights_bit = heights_bit;
    plan->cells_bit = cells_bit;
    plan->cells_end = cells_end;
    plan->stream_bit = stream_bit;
    plan->axis_bit = axis_bit;
    plan->grid_bit = refs[2].at;
    plan->refs_end = refs_end;
    plan->frame_end_bit = end_bit;
    plan->rl = rl;
    plan->ms = ms;
    plan->ms_bytes = ms_bytes;
    plan->orig_cols = orig_cols;
    plan->orig_rows = orig_rows;
    plan->at = at;
    plan->count = count;
    plan->target_cols = static_cast<int>(target);
    plan->anchors = std::move(anchors);
    return true;
}

bool BuildGrownTableColumnsFrame(std::span<const std::uint8_t> frame, DwgVersion version,
                                 const Table& model, std::int64_t frame_start_bit, int at,
                                 int count, std::vector<std::uint8_t>* out, std::string* why) {
    TableColumnInsertPlan plan;
    if (!PlanTableColumnInsert(frame, version, model, frame_start_bit, at, count, &plan,
                               why)) {
        return false;
    }
    at = plan.at;

    BitWriter bl_probe;
    bl_probe.WriteBL(static_cast<std::uint32_t>(plan.target_cols));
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

    const auto anchor_of = [&](std::size_t cell) -> const TableColumnAnchorExtend* {
        for (const auto& a : plan.anchors)
            if (a.cell == cell) return &a;
        return nullptr;
    };

    const auto new_cell_covered = [&](int row, int col) -> bool {
        for (const auto& a : plan.anchors) {
            if (row >= a.row && row < a.row + a.height && col >= a.col &&
                col < a.col + a.new_width)
                return true;
        }
        return false;
    };

    std::vector<table_bit::RawRef> refs;
    if (!WalkStreamRefs(frame, plan.axis_bit, plan.frame_end_bit, &refs, why)) return false;
    std::int64_t anchor_grow_bits = 0;
    for (const auto& a : plan.anchors) {
        BitWriter aw;
        aw.WriteBL(static_cast<std::uint32_t>(a.new_width));
        anchor_grow_bits += aw.BitPosition() - (a.mw_end - a.mw_bit);
    }
    const std::int64_t rl_new =
        (plan.cols_bl_bit - plan.ms_end_bit) + new_bl_bits +
        (plan.rows_bl_end - plan.cols_bl_end) +
        (plan.widths_at - plan.rows_bl_end) +
        count * ref_bits +
        (plan.heights_bit - plan.widths_at) +
        (plan.cells_end - plan.heights_bit) +
        static_cast<std::int64_t>(plan.orig_rows) * count * plain_bits +
        anchor_grow_bits +
        (plan.stream_bit - plan.cells_end);

    const std::int64_t stream_len =
        (plan.refs_end - plan.stream_bit) +
        static_cast<std::int64_t>(plan.orig_rows) * count * 8;
    if (rl_new <= 0 || stream_len <= 0) {
        *why = "加列后位账不合（rl=" + std::to_string(rl_new) + " stream=" +
               std::to_string(stream_len) + "）";
        return false;
    }
    const std::int64_t total_bits = rl_new + stream_len;
    const std::int64_t pad = (8 - total_bits % 8) % 8;
    const std::int64_t body_bytes = (total_bits + pad) / 8;
    if (body_bytes <= 0 || body_bytes >= 0x8000) {
        *why = "加列后帧体 " + std::to_string(body_bytes) + " B 越出 MS 单字节射程";
        return false;
    }

    BitWriter w;
    w.WriteMS(static_cast<std::uint32_t>(body_bytes));
    w.CopyBitsFrom(frame, plan.ms_end_bit, plan.rl_bit - plan.ms_end_bit);
    w.WriteRL(static_cast<std::uint32_t>(rl_new));
    w.CopyBitsFrom(frame, plan.rl_bit + 32, plan.cols_bl_bit - (plan.rl_bit + 32));
    w.WriteBL(static_cast<std::uint32_t>(plan.target_cols));
    w.CopyBitsFrom(frame, plan.cols_bl_end, plan.rows_bl_end - plan.cols_bl_end);
    w.CopyBitsFrom(frame, plan.rows_bl_end, plan.widths_at - plan.rows_bl_end);
    for (int k = 0; k < count; ++k) {
        w.CopyBitsFrom(frame, plan.ref_start, ref_bits);
    }
    w.CopyBitsFrom(frame, plan.widths_at, plan.heights_bit - plan.widths_at);
    w.CopyBitsFrom(frame, plan.heights_bit, plan.cells_bit - plan.heights_bit);

    for (int r = 0; r < plan.orig_rows; ++r) {
        const std::size_t base = static_cast<std::size_t>(r) * plan.orig_cols;
        for (std::size_t c = base; c < base + static_cast<std::size_t>(at); ++c) {
            const auto* a = anchor_of(c);
            if (a == nullptr) {
                w.CopyBitsFrom(frame, spans[c].first, spans[c].second - spans[c].first);
                continue;
            }
            w.CopyBitsFrom(frame, spans[c].first, a->mw_bit - spans[c].first);
            w.WriteBL(static_cast<std::uint32_t>(a->new_width));
            w.CopyBitsFrom(frame, a->mw_end, spans[c].second - a->mw_end);
        }
        for (int k = 0; k < count; ++k) {
            const bool covered = new_cell_covered(r, at + k);
            w.CopyBitsFrom(covered ? covered_cell : plain_cell, 0,
                           covered ? covered_bits : plain_bits);
        }
        for (std::size_t c = base + static_cast<std::size_t>(at);
             c < base + static_cast<std::size_t>(plan.orig_cols); ++c) {
            const auto* a = anchor_of(c);
            if (a == nullptr) {
                w.CopyBitsFrom(frame, spans[c].first, spans[c].second - spans[c].first);
                continue;
            }
            w.CopyBitsFrom(frame, spans[c].first, a->mw_bit - spans[c].first);
            w.WriteBL(static_cast<std::uint32_t>(a->new_width));
            w.CopyBitsFrom(frame, a->mw_end, spans[c].second - a->mw_end);
        }
    }
    w.CopyBitsFrom(frame, plan.cells_end, plan.stream_bit - plan.cells_end);

    w.CopyBitsFrom(frame, plan.stream_bit, plan.grid_bit - plan.stream_bit);
    {
        std::size_t p = 2;
        for (int r = 0; r < plan.orig_rows; ++r) {
            for (int c = 0; c < plan.orig_cols; ++c) {
                const std::size_t idx = static_cast<std::size_t>(r) * plan.orig_cols +
                                        static_cast<std::size_t>(c);
                const std::int64_t start = refs[p].at;
                const std::int64_t end = refs[p].at + 8 +
                                         static_cast<std::int64_t>(refs[p].counter) * 8;
                if (c == at) {
                    for (int k = 0; k < count; ++k) w.WriteRC(0x50);
                }
                w.CopyBitsFrom(frame, start, end - start);
                ++p;
                if (model.Cells()[idx].has_text_style_slot) {

                    const std::int64_t ts_end = refs[p].at + 8 +
                                                static_cast<std::int64_t>(refs[p].counter) * 8;
                    w.CopyBitsFrom(frame, refs[p].at, ts_end - refs[p].at);
                    ++p;
                }
            }
            if (at == plan.orig_cols) {

                for (int k = 0; k < count; ++k) w.WriteRC(0x50);
            }
        }
    }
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
