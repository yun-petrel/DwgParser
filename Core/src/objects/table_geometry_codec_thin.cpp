#include <utility>

#include "dwg/core/objects/table_geometry_codec.hpp"
#include "table_geometry_codec_detail.hpp"

namespace dwg::core::objects {
namespace table_detail {
namespace {

bool ParseThinValueUnion(io::BitReader& br, TableCadValue* v) {
    v->unknown_92 = br.ReadBL();
    v->format_flags = br.ReadBL();
    v->data_type = br.ReadBL();
    switch (v->data_type) {
        case 0: break;
        case 1:
        case 512: v->long_value = br.ReadBL(); break;
        case 2: v->double_value = br.ReadBD(); break;
        case 4: {
            const std::int32_t len = br.ReadBS();
            if (len < 0 || len > 0x10000) return false;
            v->bytes.resize(static_cast<std::size_t>(len));
            for (auto& b : v->bytes) b = br.ReadRC();
            break;
        }
        case 8: {
            const std::int32_t sz = br.ReadBL();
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
        default: return false;
    }
    v->unit = br.ReadBL();
    v->value_300 = br.ReadTV();
    v->value_300_trailing_nul = br.LastTvTrailingNul();
    if (v->unit != 12) {
        v->value_302 = br.ReadTV();
        v->value_302_trailing_nul = br.LastTvTrailingNul();
    }
    return true;
}

void WriteThinValueUnion(WriteCtx& ctx, const TableCadValue& v) {
    io::BitWriter& w = *ctx.w;
    w.WriteBL(v.unknown_92);
    w.WriteBL(v.format_flags);
    w.WriteBL(static_cast<std::uint32_t>(v.data_type));
    switch (v.data_type) {
        case 0: break;
        case 1:
        case 512: w.WriteBL(static_cast<std::uint32_t>(v.long_value)); break;
        case 2: w.WriteBD(v.double_value); break;
        case 4:
            w.WriteBS(static_cast<std::int16_t>(v.bytes.size()));
            for (const auto b : v.bytes) w.WriteRC(b);
            break;
        case 8:
            w.WriteBL(static_cast<std::uint32_t>(v.bytes.size()));
            for (const auto b : v.bytes) w.WriteRC(b);
            break;
        case 16:
            w.WriteBL(v.point_count);
            if (v.point_count > 0) {
                w.WriteBD(v.px);
                w.WriteBD(v.py);
            }
            break;
        case 32:
            w.WriteBL(v.point_count);
            if (v.point_count > 0) {
                w.WriteBD(v.px);
                w.WriteBD(v.py);
                w.WriteBD(v.pz);
            }
            break;
        case 64: break;
        default: break;
    }
    w.WriteBL(static_cast<std::uint32_t>(v.unit));
    ctx.Tv(v.value_300, v.value_300_trailing_nul);
    if (v.unit != 12) ctx.Tv(v.value_302, v.value_302_trailing_nul);
}

}

bool ParseThinTable(io::BitReader& br, TableGeometryValue* out) {
    const bool r2007_plus = out->r2007_plus;
    ParseInsertPrefix(br, false, out);
    TableThinBody& t = out->thin;

    t.table_flag = br.ReadBS();
    br.Read3BD(t.horiz_x, t.horiz_y, t.horiz_z);

    t.cols = br.ReadBL();
    t.rows = br.ReadBL();
    if (t.cols < 0 || t.cols > 5000 || t.rows < 0 || t.rows > 5000) return false;
    t.col_widths.reserve(static_cast<std::size_t>(t.cols));
    for (std::int32_t i = 0; i < t.cols; ++i) t.col_widths.push_back(br.ReadBD());
    t.row_heights.reserve(static_cast<std::size_t>(t.rows));
    for (std::int32_t i = 0; i < t.rows; ++i) t.row_heights.push_back(br.ReadBD());

    const std::int64_t limit = r2007_plus ? br.StringStreamStartBit() : -1;
    if (r2007_plus && limit <= 0) return false;
    const std::int64_t num_cells = static_cast<std::int64_t>(t.cols) * t.rows;
    if (num_cells > 250000) return false;
    t.cells.reserve(static_cast<std::size_t>(num_cells));
    for (std::int64_t i = 0; i < num_cells; ++i) {
        if (r2007_plus && br.BitPosition() + 16 > limit) return false;
        TableCellThinValue c;
        c.type = br.ReadBS();
        c.edge_flags = br.ReadRC();
        c.is_merged = br.ReadB();
        c.is_autofit = br.ReadB();
        c.merged_width = br.ReadBL();
        c.merged_height = br.ReadBL();
        c.rotation = br.ReadBD();
        switch (c.type) {
            case 1:

                if (!r2007_plus) {
                    c.text = br.ReadTV();
                    c.text_trailing_nul = br.LastTvTrailingNul();
                }
                break;
            case 2: {
                c.block_scale = br.ReadBD();
                c.has_atts = br.ReadB();
                if (c.has_atts) {
                    const std::int32_t natts = br.ReadBS();
                    if (natts < 0 || natts > 4096) return false;
                    c.atts.reserve(static_cast<std::size_t>(natts));
                    for (std::int32_t a = 0; a < natts; ++a) {
                        TableCellThinValue::Att at;
                        const auto h = br.ReadHandle();
                        at.code = h.code;
                        at.handle_value = h.value;
                        at.index = br.ReadBS();
                        at.text = br.ReadTV();
                        at.text_trailing_nul = br.LastTvTrailingNul();
                        c.atts.push_back(std::move(at));
                    }
                }
                break;
            }
            default: break;
        }

        c.has_override = br.ReadB();
        if (c.has_override) {
            c.override_flags = br.ReadBL();
            c.virtual_edge = br.ReadRC();
            const std::uint32_t f = c.override_flags;
            if ((f & 0x00001) != 0) c.alignment = br.ReadBS();
            if ((f & 0x00002) != 0) c.bg_fill_none = br.ReadB();
            if ((f & 0x00004) != 0) ParseCmc(br, &c.bg_color);
            if ((f & 0x00008) != 0) ParseCmc(br, &c.content_color);
            if ((f & 0x00020) != 0) c.text_height = br.ReadBD();
            if ((f & 0x00040) != 0) ParseCmc(br, &c.top_color);
            if ((f & 0x00400) != 0) c.top_lw = br.ReadBS();
            if ((f & 0x04000) != 0) c.top_vis = br.ReadBS();
            if ((f & 0x00080) != 0) ParseCmc(br, &c.right_color);
            if ((f & 0x00800) != 0) c.right_lw = br.ReadBS();
            if ((f & 0x08000) != 0) c.right_vis = br.ReadBS();
            if ((f & 0x00100) != 0) ParseCmc(br, &c.bottom_color);
            if ((f & 0x01000) != 0) c.bottom_lw = br.ReadBS();
            if ((f & 0x10000) != 0) c.bottom_vis = br.ReadBS();
            if ((f & 0x00200) != 0) ParseCmc(br, &c.left_color);
            if ((f & 0x02000) != 0) c.left_lw = br.ReadBS();
            if ((f & 0x20000) != 0) c.left_vis = br.ReadBS();
        }

        if (r2007_plus && !ParseThinValueUnion(br, &c.value)) return false;
        if (r2007_plus && br.BitPosition() > limit) return false;
        t.cells.push_back(std::move(c));
    }

    t.has_override = br.ReadB();
    if (t.has_override) {
        t.override_flags = br.ReadBL();
        const std::uint32_t f = t.override_flags;
        if ((f & 0x00001) != 0) t.title_suppressed = br.ReadB();
        if ((f & 0x00004) != 0) t.flow_direction = br.ReadBS();
        if ((f & 0x00008) != 0) t.horz_margin = br.ReadBD();
        if ((f & 0x0010) != 0) t.vert_margin = br.ReadBD();
        if ((f & 0x0020) != 0) ParseCmc(br, &t.title_color);
        if ((f & 0x0040) != 0) ParseCmc(br, &t.header_color);
        if ((f & 0x0080) != 0) ParseCmc(br, &t.data_color);
        if ((f & 0x0100) != 0) t.title_fill_none = br.ReadB();
        if ((f & 0x0200) != 0) t.header_fill_none = br.ReadB();
        if ((f & 0x0400) != 0) t.data_fill_none = br.ReadB();
        if ((f & 0x0800) != 0) ParseCmc(br, &t.title_fill);
        if ((f & 0x1000) != 0) ParseCmc(br, &t.header_fill);
        if ((f & 0x2000) != 0) ParseCmc(br, &t.data_fill);
        if ((f & 0x4000) != 0) t.title_align = br.ReadBS();
        if ((f & 0x8000) != 0) t.header_align = br.ReadBS();
        if ((f & 0x10000) != 0) t.data_align = br.ReadBS();
        if ((f & 0x100000) != 0) t.title_h = br.ReadBD();
        if ((f & 0x200000) != 0) t.header_h = br.ReadBD();
        if ((f & 0x400000) != 0) t.data_h = br.ReadBD();
    }
    for (int g = 0; g < 3; ++g) {
        TableThinBody::BorderGroup& bg = t.border_groups[g];
        bg.present = br.ReadB();
        if (!bg.present) continue;
        bg.flags = br.ReadBL();
        for (int b = 0; b < 18; ++b) {
            if ((bg.flags & (1u << b)) == 0) continue;
            if (g == 0) {
                TableCmcValue cv;
                ParseCmc(br, &cv);
                bg.colors.push_back(std::move(cv));
            } else {
                bg.values.push_back(br.ReadBS());
            }
        }
    }

    if (r2007_plus && br.BitPosition() != limit) return false;
    return true;
}

void WriteThinTable(WriteCtx& ctx, const TableGeometryValue& g, bool r2007_plus) {
    io::BitWriter& w = *ctx.w;
    const TableThinBody& t = g.thin;

    WriteInsertPrefix(ctx, false, g);

    w.WriteBS(t.table_flag);
    w.Write3BD(t.horiz_x, t.horiz_y, t.horiz_z);

    w.WriteBL(static_cast<std::uint32_t>(t.cols));
    w.WriteBL(static_cast<std::uint32_t>(t.rows));
    for (const double v : t.col_widths) w.WriteBD(v);
    for (const double v : t.row_heights) w.WriteBD(v);

    for (const auto& c : t.cells) {
        w.WriteBS(c.type);
        w.WriteRC(c.edge_flags);
        w.WriteB(c.is_merged);
        w.WriteB(c.is_autofit);
        w.WriteBL(c.merged_width);
        w.WriteBL(c.merged_height);
        w.WriteBD(c.rotation);
        switch (c.type) {
            case 1:
                if (!r2007_plus) ctx.Tv(c.text, c.text_trailing_nul);
                break;
            case 2: {
                w.WriteBD(c.block_scale);
                w.WriteB(c.has_atts);
                if (c.has_atts) {
                    w.WriteBS(static_cast<std::int16_t>(c.atts.size()));
                    for (const auto& at : c.atts) {
                        w.WriteHandleRef(at.code, at.handle_value);
                        w.WriteBS(at.index);
                        ctx.Tv(at.text, at.text_trailing_nul);
                    }
                }
                break;
            }
            default: break;
        }
        w.WriteB(c.has_override);
        if (c.has_override) {
            w.WriteBL(c.override_flags);
            w.WriteRC(c.virtual_edge);
            const std::uint32_t f = c.override_flags;
            if ((f & 0x00001) != 0) w.WriteBS(c.alignment);
            if ((f & 0x00002) != 0) w.WriteB(c.bg_fill_none);
            if ((f & 0x00004) != 0) WriteCmc(ctx, c.bg_color);
            if ((f & 0x00008) != 0) WriteCmc(ctx, c.content_color);
            if ((f & 0x00020) != 0) w.WriteBD(c.text_height);
            if ((f & 0x00040) != 0) WriteCmc(ctx, c.top_color);
            if ((f & 0x00400) != 0) w.WriteBS(c.top_lw);
            if ((f & 0x04000) != 0) w.WriteBS(c.top_vis);
            if ((f & 0x00080) != 0) WriteCmc(ctx, c.right_color);
            if ((f & 0x00800) != 0) w.WriteBS(c.right_lw);
            if ((f & 0x08000) != 0) w.WriteBS(c.right_vis);
            if ((f & 0x00100) != 0) WriteCmc(ctx, c.bottom_color);
            if ((f & 0x01000) != 0) w.WriteBS(c.bottom_lw);
            if ((f & 0x10000) != 0) w.WriteBS(c.bottom_vis);
            if ((f & 0x00200) != 0) WriteCmc(ctx, c.left_color);
            if ((f & 0x02000) != 0) w.WriteBS(c.left_lw);
            if ((f & 0x20000) != 0) w.WriteBS(c.left_vis);
        }
        if (r2007_plus) WriteThinValueUnion(ctx, c.value);
    }

    w.WriteB(t.has_override);
    if (t.has_override) {
        w.WriteBL(t.override_flags);
        const std::uint32_t f = t.override_flags;
        if ((f & 0x00001) != 0) w.WriteB(t.title_suppressed);
        if ((f & 0x00004) != 0) w.WriteBS(t.flow_direction);
        if ((f & 0x00008) != 0) w.WriteBD(t.horz_margin);
        if ((f & 0x0010) != 0) w.WriteBD(t.vert_margin);
        if ((f & 0x0020) != 0) WriteCmc(ctx, t.title_color);
        if ((f & 0x0040) != 0) WriteCmc(ctx, t.header_color);
        if ((f & 0x0080) != 0) WriteCmc(ctx, t.data_color);
        if ((f & 0x0100) != 0) w.WriteB(t.title_fill_none);
        if ((f & 0x0200) != 0) w.WriteB(t.header_fill_none);
        if ((f & 0x0400) != 0) w.WriteB(t.data_fill_none);
        if ((f & 0x0800) != 0) WriteCmc(ctx, t.title_fill);
        if ((f & 0x1000) != 0) WriteCmc(ctx, t.header_fill);
        if ((f & 0x2000) != 0) WriteCmc(ctx, t.data_fill);
        if ((f & 0x4000) != 0) w.WriteBS(t.title_align);
        if ((f & 0x8000) != 0) w.WriteBS(t.header_align);
        if ((f & 0x10000) != 0) w.WriteBS(t.data_align);
        if ((f & 0x100000) != 0) w.WriteBD(t.title_h);
        if ((f & 0x200000) != 0) w.WriteBD(t.header_h);
        if ((f & 0x400000) != 0) w.WriteBD(t.data_h);
    }
    for (int gi = 0; gi < 3; ++gi) {
        const TableThinBody::BorderGroup& bg = t.border_groups[gi];
        w.WriteB(bg.present);
        if (!bg.present) continue;
        w.WriteBL(bg.flags);
        if (gi == 0) {
            for (const auto& c : bg.colors) WriteCmc(ctx, c);
        } else {
            for (const auto v : bg.values) w.WriteBS(v);
        }
    }
}

}
}
