#include <utility>

#include "dwg/core/objects/entity_common_section.hpp"
#include "dwg/core/objects/object_frame_rekey.hpp"
#include "dwg/core/objects/table_companion_codec.hpp"
#include "table_geometry_codec_detail.hpp"

namespace dwg::core::objects {
namespace {

using table_detail::ParseCellThick;
using table_detail::ParseCellStyle;
using table_detail::ParseCustomItems;
using table_detail::WriteCellStyle;
using table_detail::WriteCustomItems;

constexpr std::int32_t kMaxAxis = 5000;
constexpr std::int32_t kMaxCells = 10000;
constexpr std::int32_t kMaxTotalCells = 200000;

bool ParseThinValueUnion(io::BitReader& br, TableCadValue* v) {
    v->format_flags = 0;
    v->unit = 0;
    v->value_300.clear();
    v->value_302.clear();
    v->data_type = static_cast<std::int32_t>(br.ReadBL());
    switch (v->data_type) {
        case 0: v->unknown_92 = br.ReadBL(); break;
        case 1: v->long_value = br.ReadBL(); break;
        case 2: v->double_value = br.ReadBD(); break;
        case 4:
        case 0x200: {
            const std::int32_t len = static_cast<std::int32_t>(br.ReadBL());
            if (len < 0 || len > 0x200000) return false;
            v->bytes.resize(static_cast<std::size_t>(len));
            for (auto& b : v->bytes) b = br.ReadRC();
            break;
        }
        case 8: {
            const std::int32_t sz = static_cast<std::int32_t>(br.ReadBL());
            if (sz < 0 || sz > 0x10000) return false;
            v->bytes.resize(static_cast<std::size_t>(sz));
            for (auto& b : v->bytes) b = br.ReadRC();
            break;
        }
        case 16:
            v->point_count = br.ReadBL();
            if (v->point_count > 0) {
                v->px = br.ReadRD();
                v->py = br.ReadRD();
            }
            break;
        case 32:
            v->point_count = br.ReadBL();
            if (v->point_count > 0) {
                v->px = br.ReadRD();
                v->py = br.ReadRD();
                v->pz = br.ReadRD();
            }
            break;
        case 64: break;
        default: break;
    }
    return true;
}

void WriteThinValueUnion(table_detail::WriteCtx& ctx, const TableCadValue& v) {
    io::BitWriter& w = *ctx.w;
    w.WriteBL(static_cast<std::uint32_t>(v.data_type));
    switch (v.data_type) {
        case 0: w.WriteBL(v.unknown_92); break;
        case 1: w.WriteBL(static_cast<std::uint32_t>(v.long_value)); break;
        case 2: w.WriteBD(v.double_value); break;
        case 4:
        case 0x200:
            w.WriteBL(static_cast<std::uint32_t>(v.bytes.size()));
            for (const auto b : v.bytes) w.WriteRC(b);
            break;
        case 8:
            w.WriteBL(static_cast<std::uint32_t>(v.bytes.size()));
            for (const auto b : v.bytes) w.WriteRC(b);
            break;
        case 16:
            w.WriteBL(v.point_count);
            if (v.point_count > 0) {
                w.WriteRD(v.px);
                w.WriteRD(v.py);
            }
            break;
        case 32:
            w.WriteBL(v.point_count);
            if (v.point_count > 0) {
                w.WriteRD(v.px);
                w.WriteRD(v.py);
                w.WriteRD(v.pz);
            }
            break;
        case 64: break;
        default: break;
    }
}

bool ParseCustomItemsThin(io::BitReader& br, std::int32_t nd,
                          std::vector<TableCustomItemValue>* out) {
    if (nd < 0 || nd > kMaxCells) return false;
    out->reserve(static_cast<std::size_t>(nd));
    for (std::int32_t i = 0; i < nd; ++i) {
        TableCustomItemValue ci;
        ci.name = br.ReadTV();
        ci.name_trailing_nul = br.LastTvTrailingNul();
        if (!ParseThinValueUnion(br, &ci.value)) return false;
        out->push_back(std::move(ci));
    }
    return true;
}

void WriteCustomItemsThin(table_detail::WriteCtx& ctx,
                          const std::vector<TableCustomItemValue>& items) {
    for (const auto& ci : items) {
        ctx.Tv(ci.name, ci.name_trailing_nul);
        WriteThinValueUnion(ctx, ci.value);
    }
}

bool ParseCellContentThin(io::BitReader& br, TableCellContentValue* cc) {
    cc->content_type = static_cast<std::int32_t>(br.ReadBL());
    if (cc->content_type == 1 && !ParseThinValueUnion(br, &cc->value)) return false;
    const std::int32_t num_attrs = static_cast<std::int32_t>(br.ReadBL());
    if (num_attrs < 0 || num_attrs > kMaxCells) return false;
    cc->attrs.reserve(static_cast<std::size_t>(num_attrs));
    for (std::int32_t i = 0; i < num_attrs; ++i) {
        TableCellContentValue::Attr a;
        a.value = br.ReadTV();
        a.value_trailing_nul = br.LastTvTrailingNul();
        a.index = static_cast<std::int32_t>(br.ReadBL());
        cc->attrs.push_back(std::move(a));
    }
    cc->content_format_flag = br.ReadBS();
    if (cc->content_format_flag != 0) table_detail::ParseContentFormat(br, &cc->content_format);
    return true;
}

void WriteCellContentThin(table_detail::WriteCtx& ctx, const TableCellContentValue& cc) {
    io::BitWriter& w = *ctx.w;
    w.WriteBL(static_cast<std::uint32_t>(cc.content_type));
    if (cc.content_type == 1) WriteThinValueUnion(ctx, cc.value);
    w.WriteBL(static_cast<std::uint32_t>(cc.attrs.size()));
    for (const auto& a : cc.attrs) {
        ctx.Tv(a.value, a.value_trailing_nul);
        w.WriteBL(static_cast<std::uint32_t>(a.index));
    }
    w.WriteBS(cc.content_format_flag);
    if (cc.content_format_flag != 0) table_detail::WriteContentFormat(ctx, cc.content_format);
}

bool ParseCellThin(io::BitReader& br, TableCellThickValue* c) {
    c->state_flags = br.ReadBL();
    c->tooltip = br.ReadTV();
    c->tooltip_trailing_nul = br.LastTvTrailingNul();
    c->custom_data = br.ReadBL();
    const std::int32_t nd = static_cast<std::int32_t>(br.ReadBL());
    if (!ParseCustomItemsThin(br, nd, &c->custom_items)) return false;
    c->link_flag = br.ReadBL();
    if (c->link_flag != 0) {
        c->link_rows = br.ReadBL();
        c->link_cols = br.ReadBL();
        c->link_unknown = br.ReadBL();
    }
    const std::int32_t ncc = static_cast<std::int32_t>(br.ReadBL());
    if (ncc < 0 || ncc > kMaxCells) return false;
    c->contents.reserve(static_cast<std::size_t>(ncc));
    for (std::int32_t i = 0; i < ncc; ++i) {
        TableCellContentValue cc;
        if (!ParseCellContentThin(br, &cc)) return false;
        c->contents.push_back(std::move(cc));
    }
    table_detail::ParseCellStyle(br, &c->cell_style);
    c->style_id = br.ReadBL();
    c->geom_flag = br.ReadBL();
    if (c->geom_flag != 0) {
        c->geom_data_flag = br.ReadBL();
        c->geom_width_w_gap = br.ReadBD();
        c->geom_height_w_gap = br.ReadBD();
        const std::int32_t ng = static_cast<std::int32_t>(br.ReadBL());
        if (ng < 0 || ng > kMaxCells) return false;
        c->geom_items.reserve(static_cast<std::size_t>(ng));
        for (std::int32_t i = 0; i < ng; ++i) {
            TableCellThickValue::GeomItem gi;
            br.Read3BD(gi.dtl_x, gi.dtl_y, gi.dtl_z);
            br.Read3BD(gi.dc_x, gi.dc_y, gi.dc_z);
            gi.content_width = br.ReadBD();
            gi.content_height = br.ReadBD();
            gi.width = br.ReadBD();
            gi.height = br.ReadBD();
            gi.unknown = br.ReadBL();
            c->geom_items.push_back(std::move(gi));
        }
    }
    return true;
}

void WriteCellThin(table_detail::WriteCtx& ctx, const TableCellThickValue& c) {
    io::BitWriter& w = *ctx.w;
    w.WriteBL(c.state_flags);
    ctx.Tv(c.tooltip, c.tooltip_trailing_nul);
    w.WriteBL(c.custom_data);
    w.WriteBL(static_cast<std::uint32_t>(c.custom_items.size()));
    WriteCustomItemsThin(ctx, c.custom_items);
    w.WriteBL(c.link_flag);
    if (c.link_flag != 0) {
        w.WriteBL(c.link_rows);
        w.WriteBL(c.link_cols);
        w.WriteBL(c.link_unknown);
    }
    w.WriteBL(static_cast<std::uint32_t>(c.contents.size()));
    for (const auto& cc : c.contents) WriteCellContentThin(ctx, cc);
    table_detail::WriteCellStyle(ctx, c.cell_style);
    w.WriteBL(c.style_id);
    w.WriteBL(c.geom_flag);
    if (c.geom_flag != 0) {
        w.WriteBL(c.geom_data_flag);
        w.WriteBD(c.geom_width_w_gap);
        w.WriteBD(c.geom_height_w_gap);
        w.WriteBL(static_cast<std::uint32_t>(c.geom_items.size()));
        for (const auto& gi : c.geom_items) {
            w.Write3BD(gi.dtl_x, gi.dtl_y, gi.dtl_z);
            w.Write3BD(gi.dc_x, gi.dc_y, gi.dc_z);
            w.WriteBD(gi.content_width);
            w.WriteBD(gi.content_height);
            w.WriteBD(gi.width);
            w.WriteBD(gi.height);
            w.WriteBL(gi.unknown);
        }
    }
}

bool ParseContentBody(io::BitReader& br, bool r2007_plus, TableThickBody& t) {
    t.table_name = br.ReadTV();
    t.table_name_trailing_nul = br.LastTvTrailingNul();
    t.description = br.ReadTV();
    t.description_trailing_nul = br.LastTvTrailingNul();

    const std::int32_t num_cols = static_cast<std::int32_t>(br.ReadBL());
    if (num_cols < 0 || num_cols > kMaxAxis) return false;
    t.columns.reserve(static_cast<std::size_t>(num_cols));
    for (std::int32_t i = 0; i < num_cols; ++i) {
        TableThickBody::Column col;
        col.name = br.ReadTV();
        col.name_trailing_nul = br.LastTvTrailingNul();
        col.custom_data = br.ReadBL();
        const std::int32_t nd = static_cast<std::int32_t>(br.ReadBL());
        if (r2007_plus) {
            if (nd < 0 || nd > kMaxCells) return false;
            ParseCustomItems(br, nd, &col.custom_items);
        } else {
            if (!ParseCustomItemsThin(br, nd, &col.custom_items)) return false;
        }
        ParseCellStyle(br, &col.style);
        col.style_id = br.ReadBL();
        col.width = br.ReadBD();
        t.columns.push_back(std::move(col));
    }

    const std::int32_t num_rows = static_cast<std::int32_t>(br.ReadBL());
    if (num_rows < 0 || num_rows > kMaxAxis) return false;
    std::int32_t total_cells = 0;
    t.rows.reserve(static_cast<std::size_t>(num_rows));
    for (std::int32_t i = 0; i < num_rows; ++i) {
        TableThickBody::Row row;
        const std::int32_t ncells = static_cast<std::int32_t>(br.ReadBL());
        if (ncells < 0 || ncells > kMaxCells || total_cells + ncells > kMaxTotalCells)
            return false;
        total_cells += ncells;
        row.cells.reserve(static_cast<std::size_t>(ncells));
        for (std::int32_t j = 0; j < ncells; ++j) {
            TableCellThickValue c;
            const bool ok = r2007_plus ? (ParseCellThick(br, &c), true) : ParseCellThin(br, &c);
            if (!ok) return false;
            row.cells.push_back(std::move(c));
        }
        row.custom_data = br.ReadBL();
        const std::int32_t nd = static_cast<std::int32_t>(br.ReadBL());
        if (r2007_plus) {
            if (nd < 0 || nd > kMaxCells) return false;
            ParseCustomItems(br, nd, &row.custom_items);
        } else {
            if (!ParseCustomItemsThin(br, nd, &row.custom_items)) return false;
        }
        ParseCellStyle(br, &row.style);
        row.style_id = br.ReadBL();
        row.height = br.ReadBD();
        t.rows.push_back(std::move(row));
    }

    t.num_field_refs = br.ReadBL();
    if (static_cast<std::int32_t>(t.num_field_refs) < 0 ||
        static_cast<std::int32_t>(t.num_field_refs) > kMaxCells)
        return false;
    ParseCellStyle(br, &t.base_style);
    const std::int32_t num_merged = static_cast<std::int32_t>(br.ReadBL());
    if (num_merged < 0 || num_merged > 100000) return false;
    t.merged.reserve(static_cast<std::size_t>(num_merged));
    for (std::int32_t i = 0; i < num_merged; ++i) {
        TableThickBody::MergedRect m;
        m.top = br.ReadBL();
        m.left = br.ReadBL();
        m.bottom = br.ReadBL();
        m.right = br.ReadBL();
        t.merged.push_back(m);
    }
    return true;
}

void WriteContentBody(table_detail::WriteCtx& ctx, bool r2007_plus, const TableThickBody& t) {
    io::BitWriter& w = *ctx.w;
    ctx.Tv(t.table_name, t.table_name_trailing_nul);
    ctx.Tv(t.description, t.description_trailing_nul);

    w.WriteBL(static_cast<std::uint32_t>(t.columns.size()));
    for (const auto& col : t.columns) {
        ctx.Tv(col.name, col.name_trailing_nul);
        w.WriteBL(col.custom_data);
        w.WriteBL(static_cast<std::uint32_t>(col.custom_items.size()));
        if (r2007_plus)
            WriteCustomItems(ctx, col.custom_items);
        else
            WriteCustomItemsThin(ctx, col.custom_items);
        WriteCellStyle(ctx, col.style);
        w.WriteBL(col.style_id);
        w.WriteBD(col.width);
    }

    w.WriteBL(static_cast<std::uint32_t>(t.rows.size()));
    for (const auto& row : t.rows) {
        w.WriteBL(static_cast<std::uint32_t>(row.cells.size()));
        for (const auto& c : row.cells) {
            if (r2007_plus)
                table_detail::WriteCellThick(ctx, c);
            else
                WriteCellThin(ctx, c);
        }
        w.WriteBL(row.custom_data);
        w.WriteBL(static_cast<std::uint32_t>(row.custom_items.size()));
        if (r2007_plus)
            WriteCustomItems(ctx, row.custom_items);
        else
            WriteCustomItemsThin(ctx, row.custom_items);
        WriteCellStyle(ctx, row.style);
        w.WriteBL(row.style_id);
        w.WriteBD(row.height);
    }

    w.WriteBL(t.num_field_refs);
    WriteCellStyle(ctx, t.base_style);
    w.WriteBL(static_cast<std::uint32_t>(t.merged.size()));
    for (const auto& m : t.merged) {
        w.WriteBL(m.top);
        w.WriteBL(m.left);
        w.WriteBL(m.bottom);
        w.WriteBL(m.right);
    }
}

}

bool TryParseTableContentFrame(io::BitReader& br, DwgVersion version,
                               std::int64_t data_end_bits,
                               TableContentCompanionValue* out) {
    if (out == nullptr) return false;
    out->r2007_plus = IsR2007Plus(version);
    try {

        out->has_string_region = out->r2007_plus && br.StringStreamStartBit() > 0;
        if (!ParseContentBody(br, out->r2007_plus, out->body)) return false;

        if (out->r2007_plus) {

            const std::int64_t string_start = br.StringStreamStartBit();
            if (string_start <= 0 || br.BitPosition() != string_start) return false;
        } else {

            const std::int64_t tail = data_end_bits - br.BitPosition();
            if (tail < 0 || tail > 64) return false;
        }
    } catch (const io::BitStreamError&) {
        return false;
    }
    return true;
}

void WriteTableContentFrame(io::BitWriter& w, DwgVersion version,
                            const TableContentCompanionValue& g,
                            std::int64_t* string_payload_bits) {

    const bool dst_r2007_plus = IsR2007Plus(version);
    std::vector<std::pair<std::string, bool>> strings;
    table_detail::WriteCtx ctx;
    ctx.w = &w;
    const bool central = dst_r2007_plus && g.has_string_region;
    if (central) {
        ctx.strings = &strings;
    } else if (dst_r2007_plus) {
        ctx.tu_inline = true;
    }

    WriteContentBody(ctx, dst_r2007_plus, g.body);

    std::int64_t payload_bits = 0;
    if (central) {
        const std::int64_t cs = w.BitPosition();
        for (const auto& [v, nul] : strings) table_detail::WriteTvTu(w, v, nul);
        payload_bits = w.BitPosition() - cs;
    }
    if (string_payload_bits != nullptr) *string_payload_bits = payload_bits;
}

bool TryParseTableGeometryFrame(io::BitReader& br, DwgVersion version,
                                TableGeometryCompanionValue* out) {
    if (out == nullptr) return false;
    out->r2007_plus = IsR2007Plus(version);
    try {
        const std::int32_t num_rows = static_cast<std::int32_t>(br.ReadBL());
        if (num_rows < 0 || num_rows > kMaxAxis) return false;
        const std::int32_t num_cols = static_cast<std::int32_t>(br.ReadBL());
        if (num_cols < 0 || num_cols > kMaxAxis) return false;
        const std::int32_t num_cells = static_cast<std::int32_t>(br.ReadBL());
        if (num_cells < 0 || num_cells > kMaxCells) return false;
        out->rows = num_rows;
        out->cols = num_cols;
        out->cells.reserve(static_cast<std::size_t>(num_cells));
        for (std::int32_t i = 0; i < num_cells; ++i) {
            TableGeometryCompanionValue::Cell cell;
            cell.geom_data_flag = br.ReadBL();
            cell.width_with_gap = br.ReadBD();
            cell.height_with_gap = br.ReadBD();
            const std::int32_t num_geom = static_cast<std::int32_t>(br.ReadBL());
            if (num_geom < 0 || num_geom > kMaxCells) return false;
            cell.blocks.reserve(static_cast<std::size_t>(num_geom));
            for (std::int32_t j = 0; j < num_geom; ++j) {
                TableGeometryCompanionValue::Block b;
                br.Read3BD(b.top_left_x, b.top_left_y, b.top_left_z);
                br.Read3BD(b.center_x, b.center_y, b.center_z);
                b.content_width = br.ReadBD();
                b.content_height = br.ReadBD();
                b.width = br.ReadBD();
                b.height = br.ReadBD();
                b.unknown = br.ReadBL();
                cell.blocks.push_back(std::move(b));
            }
            out->cells.push_back(std::move(cell));
        }
        if (out->r2007_plus) out->has_strings = br.ReadB();
    } catch (const io::BitStreamError&) {
        return false;
    }
    return true;
}

void WriteTableGeometryFrame(io::BitWriter& w, DwgVersion version,
                             const TableGeometryCompanionValue& g) {
    const bool r2007_plus = IsR2007Plus(version);
    w.WriteBL(static_cast<std::uint32_t>(g.rows));
    w.WriteBL(static_cast<std::uint32_t>(g.cols));
    w.WriteBL(static_cast<std::uint32_t>(g.cells.size()));
    for (const auto& cell : g.cells) {
        w.WriteBL(cell.geom_data_flag);
        w.WriteBD(cell.width_with_gap);
        w.WriteBD(cell.height_with_gap);
        w.WriteBL(static_cast<std::uint32_t>(cell.blocks.size()));
        for (const auto& b : cell.blocks) {
            w.Write3BD(b.top_left_x, b.top_left_y, b.top_left_z);
            w.Write3BD(b.center_x, b.center_y, b.center_z);
            w.WriteBD(b.content_width);
            w.WriteBD(b.content_height);
            w.WriteBD(b.width);
            w.WriteBD(b.height);
            w.WriteBL(b.unknown);
        }
    }
    if (r2007_plus) w.WriteB(g.has_strings);
}

bool SpliceTableContentRowGrow(std::span<const std::uint8_t> objects,
                               std::uint64_t ms_start, std::uint64_t frame_end,
                               DwgVersion version, int at, int count,
                               std::vector<std::uint8_t>* out, std::string* why) {
    if (count < 1) {
        *why = "count < 1";
        return false;
    }
    if (IsR2007Plus(version)) {
        *why = "R2007+ 集中串区形不在射程（pre-R2007 薄形刀）";
        return false;
    }
    if (frame_end <= ms_start + 4 || frame_end > objects.size()) {
        *why = "531 帧界不合";
        return false;
    }

    io::BitReader br(objects, 0);
    br.SeekBits(static_cast<std::int64_t>(ms_start) * 8);
    const std::uint32_t ms = br.ReadMS();
    if (ms >= 0x8000) {
        *why = "MS 4 字节转义形不在射程";
        return false;
    }
    const std::int64_t ms_end_bit = br.BitPosition();
    (void)br.ReadBS();
    const std::int64_t rl_bit = br.BitPosition();
    const std::uint32_t rl = br.ReadRL();
    const std::int64_t rl_end_bit = br.BitPosition();
    (void)br.ReadHandle();
    for (int guard = 0; guard < 4096; ++guard) {
        const std::int16_t size = br.ReadBS();
        if (size <= 0) break;
        (void)br.ReadHandle();
        for (std::int16_t i = 0; i < size; ++i) (void)br.ReadRC();
    }
    if (br.ReadBL() > 100000) {
        *why = "531 帧 reactors 越界";
        return false;
    }
    if (IsR2004Plus(version)) (void)br.ReadB();
    if (static_cast<std::uint16_t>(version) >=
        static_cast<std::uint16_t>(DwgVersion::kAc1027)) {
        (void)br.ReadB();
    }
    const std::int64_t head_end = br.BitPosition();

    EntityCommonSection sec{};
    sec.ms_consumed = 2;
    sec.ms_size = ms;
    sec.r2010_umc_len = 0;
    sec.bitsize = rl;
    const std::int64_t hs =
        EntityHandleStreamStartBit(objects, ms_start, sec, version);
    const std::int64_t crc_pos = static_cast<std::int64_t>(frame_end) - 2;
    if (hs <= head_end || hs > crc_pos * 8) {
        *why = "531 句柄流锚越界";
        return false;
    }
    if (rl != static_cast<std::uint32_t>(hs - ms_end_bit)) {
        *why = "RL 计锚与读侧锚不互证（rl=" + std::to_string(rl) + "）";
        return false;
    }

    io::BitReader gr(objects, 0);
    gr.SeekBits(head_end);
    TableContentCompanionValue g;
    if (!TryParseTableContentFrame(gr, version, hs, &g)) {
        *why = "531 内容段解析失败";
        return false;
    }

    auto& rows = g.body.rows;
    if (rows.empty()) {
        *why = "源 531 无同形行可拷";
        return false;
    }
    if (at < 0 || at > static_cast<int>(rows.size())) {
        *why = "插入行号越界";
        return false;
    }
    if (static_cast<int>(rows.size()) + count > kMaxAxis) {
        *why = "目标行数越上限";
        return false;
    }
    const auto src = static_cast<std::size_t>(
        at < static_cast<int>(rows.size()) ? at : static_cast<int>(rows.size()) - 1);
    rows.insert(rows.begin() + at, static_cast<std::size_t>(count), rows[src]);
    for (auto& r : g.body.merged) {
        if (r.top >= static_cast<std::uint32_t>(at))
            r.top += static_cast<std::uint32_t>(count);
        if (r.bottom >= static_cast<std::uint32_t>(at))
            r.bottom += static_cast<std::uint32_t>(count);
    }

    io::BitWriter cw;
    WriteTableContentFrame(cw, version, g);
    const std::int64_t content_bits = cw.BitPosition();
    auto content = cw.Take();

    const std::int64_t head_bits =
        (rl_bit - ms_end_bit) + 32 + (head_end - rl_end_bit);
    const std::int64_t stream_len = crc_pos * 8 - hs;
    const std::int64_t gap_new =
        (8 - (head_bits + content_bits + stream_len) % 8) % 8;
    const std::int64_t rl_new = head_bits + content_bits + gap_new;
    const std::int64_t body_bytes = (rl_new + stream_len) / 8;
    if (rl_new <= 0 || stream_len <= 0 || (rl_new + stream_len) % 8 != 0 ||
        body_bytes >= 0x8000) {
        *why = "涨行后位账不合（rl=" + std::to_string(rl_new) +
               " stream=" + std::to_string(stream_len) + "）";
        return false;
    }

    io::BitWriter w;
    w.WriteMS(static_cast<std::uint32_t>(body_bytes));
    w.CopyBitsFrom(objects, ms_end_bit, rl_bit - ms_end_bit);
    w.WriteRL(static_cast<std::uint32_t>(rl_new));
    w.CopyBitsFrom(objects, rl_end_bit, head_end - rl_end_bit);
    w.CopyBitsFrom(content, 0, content_bits);
    w.WriteBits(0, static_cast<int>(gap_new));
    w.CopyBitsFrom(objects, hs, stream_len);
    w.AlignByte();
    auto body = w.Take();
    if (body.size() != 2 + static_cast<std::size_t>(body_bytes)) {
        *why = "位装配自相矛盾（出 " + std::to_string(body.size()) + " B，预算 " +
               std::to_string(2 + static_cast<std::size_t>(body_bytes)) + " B）";
        return false;
    }
    body.resize(body.size() + 2, 0);
    FinalizeFrameCrc(&body);
    *out = std::move(body);
    return true;
}

}
