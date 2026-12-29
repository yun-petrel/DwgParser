#include "dwg/core/objects/table_row_shrink.hpp"

#include <string>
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

}

bool PlanTableRowShrink(std::span<const std::uint8_t> frame, DwgVersion version,
                        const Table& model, std::int64_t frame_start_bit, int target_rows,
                        TableRowShrinkPlan* plan, std::string* why) {
    *why = "";
    if (version != DwgVersion::kAc1015 && version != DwgVersion::kAc1018) {
        *why = "射程外：行数手术现服务 pre-R2007 薄形（AC1015/AC1018）同版本另存，"
               "本文件版本不在射程（AC1021+ 的整帧重发机器未移植，宁拒不写）";
        return false;
    }
    if (target_rows < 1) {
        *why = "射程外：目标行数 " + std::to_string(target_rows) + " 非法（须 ≥1）";
        return false;
    }
    const int orig_rows = model.Rows();
    const int cols = model.Columns();
    if (orig_rows < 1 || cols < 1) {
        *why = "射程外：源表行列未闭合（" + std::to_string(orig_rows) + "×" +
               std::to_string(cols) + "）⇒ 行数无法定位";
        return false;
    }
    if (target_rows >= orig_rows) {
        *why = "射程外：目标行数 " + std::to_string(target_rows) + " 不小于原行数 " +
               std::to_string(orig_rows) + "（本刀只缩不涨）";
        return false;
    }
    const auto& cell_bits = model.CellStartBits();
    if (model.Cells().size() != static_cast<std::size_t>(orig_rows) * cols ||
        cell_bits.size() != model.Cells().size() || model.CellsEndBit() < 0 ||
        model.RowsBlBit() < 0 || model.RowHeightsBit() < 0 || model.CellsBit() < 0 ||
        model.HandleAxisBit() < 0 || model.HandleStreamBit() < 0) {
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
        *why = "射程外：MS 帧长解不出或为 4 字节转义形（缩行后帧变短，2 字节形必够用）";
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
    if (rows_bl_bit <= ms_end_bit || heights_bit <= rows_bl_bit ||
        cells_bit < heights_bit || cells_end <= cells_bit ||
        cells_end > stream_bit || model_stream_bit != stream_bit || axis_bit < stream_bit ||
        axis_bit >= end_bit) {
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

    br.SeekBits(heights_bit);
    std::int64_t heights_keep = -1;
    for (int i = 0; i < orig_rows; ++i) {
        try {
            (void)BdWidth(br);
        } catch (const io::BitStreamError&) {
            *why = "行高向量走查失步（第 " + std::to_string(i) + " 枚）";
            return false;
        }
        if (i == target_rows - 1) heights_keep = br.BitPosition();
    }
    if (heights_keep < 0 || br.BitPosition() != cells_bit) {
        *why = "行高向量走查终点 ≠ cells 锚（" + std::to_string(br.BitPosition()) + " vs " +
               std::to_string(cells_bit) + "）";
        return false;
    }

    const std::size_t keep_cells = static_cast<std::size_t>(target_rows) * cols;
    const std::int64_t cells_keep = rel(cell_bits[keep_cells]);

    std::vector<RawRef> refs;
    if (!WalkStreamRefs(frame, axis_bit, end_bit, &refs, why)) return false;
    if (refs.size() < 2 + model.Cells().size()) {
        *why = "句柄流逐格段枚数不合（实到 " + std::to_string(refs.size()) + "，至少 " +
               std::to_string(2 + model.Cells().size()) + "）⇒ 轴形不在射程";
        return false;
    }
    std::size_t p = 2;
    std::int64_t grid_keep = -1;
    for (std::size_t i = 0; i < model.Cells().size(); ++i) {
        if (p >= refs.size()) {
            *why = "句柄流逐格段中途耗尽（格 " + std::to_string(i) + "）⇒ 轴形不在射程";
            return false;
        }
        const RawRef& r = refs[p];
        if (i == keep_cells) grid_keep = r.at;
        if (i < keep_cells && (r.code != 5 || r.value != 0 || r.counter != 0)) {
            *why = "保留格的句柄引用非 (5,0) 8 位形（格 " + std::to_string(i) + " code=" +
                   std::to_string(r.code) + "）⇒ 形不在射程";
            return false;
        }
        ++p;
        if (model.Cells()[i].has_text_style_slot) ++p;
    }
    if (grid_keep < 0 || p != refs.size()) {
        *why = "句柄流逐格段枚数不合（走查 " + std::to_string(p) + "，实到 " +
               std::to_string(refs.size()) + "）⇒ 轴形不在射程";
        return false;
    }
    if (grid_keep <= axis_bit || grid_keep > end_bit) {
        *why = "逐格引用段保留界不合";
        return false;
    }

    plan->ms_end_bit = ms_end_bit;
    plan->rl_bit = rl_bit;
    plan->rows_bl_bit = rows_bl_bit;
    plan->rows_bl_end = rows_bl_end;
    plan->heights_bit = heights_bit;
    plan->heights_keep = heights_keep;
    plan->cells_bit = cells_bit;
    plan->cells_keep = cells_keep;
    plan->cells_end = cells_end;
    plan->stream_bit = stream_bit;
    plan->grid_bit = refs[2].at;
    plan->grid_keep = grid_keep;
    plan->frame_end_bit = end_bit;
    plan->rl = rl;
    plan->ms = ms;
    plan->ms_bytes = ms_bytes;
    plan->orig_rows = orig_rows;
    plan->cols = cols;
    plan->target_rows = target_rows;
    return true;
}

bool BuildShrunkTableFrame(std::span<const std::uint8_t> frame, DwgVersion version,
                           const Table& model, std::int64_t frame_start_bit, int target_rows,
                           std::vector<std::uint8_t>* out, std::string* why) {
    TableRowShrinkPlan plan;
    if (!PlanTableRowShrink(frame, version, model, frame_start_bit, target_rows, &plan, why)) {
        return false;
    }

    BitWriter bl_probe;
    bl_probe.WriteBL(static_cast<std::uint32_t>(plan.target_rows));
    const std::int64_t new_bl_bits = bl_probe.BitPosition();

    const std::int64_t rl_new = (plan.rows_bl_bit - plan.ms_end_bit) + new_bl_bits +
                                (plan.heights_bit - plan.rows_bl_end) +
                                (plan.heights_keep - plan.heights_bit) +
                                (plan.cells_keep - plan.cells_bit) +
                                (plan.stream_bit - plan.cells_end);

    if (rl_new <= 0) {
        *why = "530 新位长 " + std::to_string(rl_new) +
               " 非正 ⇒ 会造出非原生帧（§1362 闸）";
        return false;
    }

    const std::int64_t stream_len = plan.grid_keep - plan.stream_bit;
    if (stream_len <= 0) {
        *why = "保留句柄流长度 " + std::to_string(stream_len) + " 不合 ⇒ 形不在射程";
        return false;
    }
    const std::int64_t total_bits = rl_new + stream_len;
    const std::int64_t pad = (8 - total_bits % 8) % 8;
    const std::int64_t body_bytes = (total_bits + pad) / 8;
    if (body_bytes <= 0 || body_bytes >= 0x8000) {
        *why = "缩行后帧体 " + std::to_string(body_bytes) + " B 越出 MS 单字节射程";
        return false;
    }

    BitWriter w;
    w.WriteMS(static_cast<std::uint32_t>(body_bytes));
    w.CopyBitsFrom(frame, plan.ms_end_bit, plan.rl_bit - plan.ms_end_bit);
    w.WriteRL(static_cast<std::uint32_t>(rl_new));
    w.CopyBitsFrom(frame, plan.rl_bit + 32, plan.rows_bl_bit - (plan.rl_bit + 32));
    w.WriteBL(static_cast<std::uint32_t>(plan.target_rows));
    w.CopyBitsFrom(frame, plan.rows_bl_end, plan.heights_bit - plan.rows_bl_end);
    w.CopyBitsFrom(frame, plan.heights_bit, plan.heights_keep - plan.heights_bit);
    w.CopyBitsFrom(frame, plan.cells_bit, plan.cells_keep - plan.cells_bit);
    w.CopyBitsFrom(frame, plan.cells_end, plan.grid_keep - plan.cells_end);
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

bool PlanTableRowRemoveAt(std::span<const std::uint8_t> frame, DwgVersion version,
                          const Table& model, std::int64_t frame_start_bit, int at, int count,
                          TableRowRemovePlan* plan, std::string* why) {
    *why = "";
    if (version != DwgVersion::kAc1015 && version != DwgVersion::kAc1018) {
        *why = "射程外：删行手术现服务 pre-R2007 薄形（AC1015/AC1018）同版本另存，"
               "本文件版本不在射程（AC1021+ 的整帧重发机器未移植，宁拒不写）";
        return false;
    }
    if (count < 1) {
        *why = "射程外：删除行数 " + std::to_string(count) + " 非法（须 ≥1）";
        return false;
    }
    if (at < 0) {
        *why = "射程外：删除起始行 " + std::to_string(at) + " 非法（须 ≥0）";
        return false;
    }
    const int orig_rows = model.Rows();
    const int cols = model.Columns();
    if (orig_rows < 1 || cols < 1) {
        *why = "射程外：源表行列未闭合（" + std::to_string(orig_rows) + "×" +
               std::to_string(cols) + "）⇒ 行数无法定位";
        return false;
    }
    if (at + count > orig_rows) {
        *why = "射程外：删除窗口 [" + std::to_string(at) + ", " + std::to_string(at + count - 1) +
               "] 越过现行数 " + std::to_string(orig_rows);
        return false;
    }
    const int target_rows = orig_rows - count;
    if (target_rows < 1) {
        *why = "射程外：删后行数 " + std::to_string(target_rows) + " < 1（至少保留 1 行）";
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

    for (std::size_t i = 0; i < cells.size(); ++i) {
        if (cells[i].is_merged_value) continue;
        const int h = cells[i].merged_height;
        if (h <= 1) continue;
        const int r = static_cast<int>(i / cols);
        if (r >= orig_rows) break;
        const bool crosses = (r < at && r + h > at) || (r < at + count && r + h > at + count);
        if (crosses) {
            *why = "射程外：合并格（行 " + std::to_string(r) + "，跨 " + std::to_string(h) +
                   " 行）跨越删窗边界 ⇒ 合并收口语义未移植（另票），宁拒不写";
            return false;
        }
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

    br.SeekBits(heights_bit);
    std::int64_t heights_keep1 = heights_bit;
    std::int64_t heights_keep2 = cells_bit;
    try {
        for (int i = 0; i < orig_rows; ++i) {
            (void)BdWidth(br);
            if (i == at - 1) heights_keep1 = br.BitPosition();
            if (i == at + count - 1) heights_keep2 = br.BitPosition();
        }
    } catch (const io::BitStreamError&) {
        *why = "行高向量走查失步";
        return false;
    }
    if (br.BitPosition() != cells_bit) {
        *why = "行高向量走查终点 ≠ cells 锚（" + std::to_string(br.BitPosition()) + " vs " +
               std::to_string(cells_bit) + "）";
        return false;
    }

    const std::int64_t cells_keep1 =
        at == 0 ? cells_bit : rel(cell_bits[static_cast<std::size_t>(at) * cols]);
    const std::int64_t cells_keep2 =
        at + count == orig_rows
            ? cells_end
            : rel(cell_bits[static_cast<std::size_t>(at + count) * cols]);

    std::vector<RawRef> refs;
    if (!WalkStreamRefs(frame, axis_bit, end_bit, &refs, why)) return false;
    const std::size_t num_cells = cells.size();
    if (refs.size() < 2 + num_cells) {
        *why = "句柄流逐格段枚数不合（实到 " + std::to_string(refs.size()) + "，至少 " +
               std::to_string(2 + num_cells) + "）⇒ 轴形不在射程";
        return false;
    }
    std::size_t p = 2;
    std::int64_t grid_keep1 = -1;
    std::int64_t grid_keep2 = -1;
    for (std::size_t i = 0; i < num_cells; ++i) {
        if (p >= refs.size()) {
            *why = "句柄流逐格段中途耗尽（格 " + std::to_string(i) + "）⇒ 轴形不在射程";
            return false;
        }
        const RawRef& r = refs[p];
        if (i == static_cast<std::size_t>(at) * cols) grid_keep1 = r.at;
        if (i == static_cast<std::size_t>(at + count) * cols) grid_keep2 = r.at;
        const bool kept = i < static_cast<std::size_t>(at) * cols ||
                          i >= static_cast<std::size_t>(at + count) * cols;
        if (kept && (r.code != 5 || r.value != 0 || r.counter != 0)) {
            *why = "保留格的句柄引用非 (5,0) 8 位形（格 " + std::to_string(i) + " code=" +
                   std::to_string(r.code) + "）⇒ 形不在射程";
            return false;
        }
        ++p;
        if (cells[i].has_text_style_slot) ++p;
    }

    const std::int64_t refs_end =
        refs.back().at + 8 + static_cast<std::int64_t>(refs.back().counter) * 8;

    if (at + count == orig_rows) grid_keep2 = refs_end;
    if (grid_keep1 < 0 || grid_keep2 < 0 || p != refs.size()) {
        *why = "句柄流逐格段枚数不合（走查 " + std::to_string(p) + "，实到 " +
               std::to_string(refs.size()) + "）⇒ 轴形不在射程";
        return false;
    }
    if (grid_keep1 <= axis_bit || grid_keep2 < grid_keep1 || refs_end < grid_keep2 ||
        refs_end > end_bit) {
        *why = "逐格引用段保留界不合";
        return false;
    }

    plan->ms_end_bit = ms_end_bit;
    plan->rl_bit = rl_bit;
    plan->rows_bl_bit = rows_bl_bit;
    plan->rows_bl_end = rows_bl_end;
    plan->heights_bit = heights_bit;
    plan->heights_keep1 = heights_keep1;
    plan->heights_keep2 = heights_keep2;
    plan->cells_bit = cells_bit;
    plan->cells_keep1 = cells_keep1;
    plan->cells_keep2 = cells_keep2;
    plan->cells_end = cells_end;
    plan->stream_bit = stream_bit;
    plan->grid_bit = refs[2].at;
    plan->grid_keep1 = grid_keep1;
    plan->grid_keep2 = grid_keep2;
    plan->refs_end = refs_end;
    plan->frame_end_bit = end_bit;
    plan->rl = rl;
    plan->ms = ms;
    plan->ms_bytes = ms_bytes;
    plan->orig_rows = orig_rows;
    plan->cols = cols;
    plan->at = at;
    plan->count = count;
    plan->target_rows = target_rows;
    return true;
}

bool BuildTableRowsRemovedFrame(std::span<const std::uint8_t> frame, DwgVersion version,
                                const Table& model, std::int64_t frame_start_bit, int at,
                                int count, std::vector<std::uint8_t>* out, std::string* why) {
    TableRowRemovePlan plan;
    if (!PlanTableRowRemoveAt(frame, version, model, frame_start_bit, at, count, &plan, why)) {
        return false;
    }

    BitWriter bl_probe;
    bl_probe.WriteBL(static_cast<std::uint32_t>(plan.target_rows));
    const std::int64_t new_bl_bits = bl_probe.BitPosition();

    const std::int64_t rl_new = (plan.rows_bl_bit - plan.ms_end_bit) + new_bl_bits +
                                (plan.heights_bit - plan.rows_bl_end) +
                                (plan.heights_keep1 - plan.heights_bit) +
                                (plan.cells_bit - plan.heights_keep2) +
                                (plan.cells_keep1 - plan.cells_bit) +
                                (plan.cells_end - plan.cells_keep2) +
                                (plan.stream_bit - plan.cells_end);

    if (rl_new <= 0) {
        *why = "530 新位长 " + std::to_string(rl_new) +
               " 非正 ⇒ 会造出非原生帧（§1362 闸）";
        return false;
    }

    const std::int64_t stream_len =
        (plan.grid_keep1 - plan.stream_bit) + (plan.refs_end - plan.grid_keep2);
    if (stream_len <= 0) {
        *why = "保留句柄流长度 " + std::to_string(stream_len) + " 不合 ⇒ 形不在射程";
        return false;
    }
    const std::int64_t total_bits = rl_new + stream_len;
    const std::int64_t pad = (8 - total_bits % 8) % 8;
    const std::int64_t body_bytes = (total_bits + pad) / 8;
    if (body_bytes <= 0 || body_bytes >= 0x8000) {
        *why = "删行后帧体 " + std::to_string(body_bytes) + " B 越出 MS 单字节射程";
        return false;
    }

    BitWriter w;
    w.WriteMS(static_cast<std::uint32_t>(body_bytes));
    w.CopyBitsFrom(frame, plan.ms_end_bit, plan.rl_bit - plan.ms_end_bit);
    w.WriteRL(static_cast<std::uint32_t>(rl_new));
    w.CopyBitsFrom(frame, plan.rl_bit + 32, plan.rows_bl_bit - (plan.rl_bit + 32));
    w.WriteBL(static_cast<std::uint32_t>(plan.target_rows));
    w.CopyBitsFrom(frame, plan.rows_bl_end, plan.heights_bit - plan.rows_bl_end);
    w.CopyBitsFrom(frame, plan.heights_bit, plan.heights_keep1 - plan.heights_bit);
    w.CopyBitsFrom(frame, plan.heights_keep2, plan.cells_bit - plan.heights_keep2);
    w.CopyBitsFrom(frame, plan.cells_bit, plan.cells_keep1 - plan.cells_bit);
    w.CopyBitsFrom(frame, plan.cells_keep2, plan.cells_end - plan.cells_keep2);
    w.CopyBitsFrom(frame, plan.cells_end, plan.stream_bit - plan.cells_end);
    w.CopyBitsFrom(frame, plan.stream_bit, plan.grid_keep1 - plan.stream_bit);
    w.CopyBitsFrom(frame, plan.grid_keep2, plan.refs_end - plan.grid_keep2);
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
