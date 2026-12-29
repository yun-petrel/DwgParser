#include "dwg/core/objects/table_geometry_codec.hpp"

#include <utility>

#include "table_geometry_codec_detail.hpp"

namespace dwg::core::objects {
namespace table_detail {
namespace {

std::size_t DecodeUtf8Cp(const std::string& s, std::size_t i, std::uint32_t* cp) {
    const auto b0 = static_cast<std::uint8_t>(s[i]);
    auto need = [&](std::size_t n) {
        if (i + n > s.size()) return false;
        for (std::size_t k = 1; k <= n; ++k) {
            if ((static_cast<std::uint8_t>(s[i + k]) & 0xC0) != 0x80) return false;
        }
        return true;
    };
    if (b0 < 0x80) { *cp = b0; return 1; }
    if ((b0 & 0xE0) == 0xC0 && need(1)) {
        *cp = (static_cast<std::uint32_t>(b0 & 0x1F) << 6) |
              (static_cast<std::uint8_t>(s[i + 1]) & 0x3F);
        return 2;
    }
    if ((b0 & 0xF0) == 0xE0 && need(2)) {
        *cp = (static_cast<std::uint32_t>(b0 & 0x0F) << 12) |
              (static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[i + 1]) & 0x3F) << 6) |
              static_cast<std::uint8_t>(s[i + 2]) & 0x3F;
        return 3;
    }
    if ((b0 & 0xF8) == 0xF0 && need(3)) {
        *cp = (static_cast<std::uint32_t>(b0 & 0x07) << 18) |
              (static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[i + 1]) & 0x3F) << 12) |
              (static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[i + 2]) & 0x3F) << 6) |
              static_cast<std::uint8_t>(s[i + 3]) & 0x3F;
        return 4;
    }
    *cp = 0xFFFD;
    return 1;
}

std::vector<std::uint16_t> ToUtf16Units(const std::string& utf8) {
    std::vector<std::uint16_t> units;
    std::size_t i = 0;
    while (i < utf8.size()) {
        std::uint32_t cp = 0;
        i += DecodeUtf8Cp(utf8, i, &cp);
        if (cp >= 0x10000) {
            units.push_back(static_cast<std::uint16_t>(0xD800 + ((cp - 0x10000) >> 10)));
            units.push_back(static_cast<std::uint16_t>(0xDC00 + ((cp - 0x10000) & 0x3FF)));
        } else {
            units.push_back(static_cast<std::uint16_t>(cp));
        }
    }
    return units;
}

}

void WriteTvTu(io::BitWriter& w, const std::string& value, bool trailing_nul) {
    std::vector<std::uint16_t> units = ToUtf16Units(value);
    if (trailing_nul) units.push_back(0);
    if (units.empty()) {
        w.WriteBS(0);
        return;
    }
    w.WriteBS(static_cast<std::int16_t>(units.size()));
    for (const auto u : units) w.WriteRS(u);
}

void WriteStringStreamSize(io::BitWriter& w, std::uint32_t data_size) {
    if (data_size < 0x8000) {
        w.WriteRS(static_cast<std::uint16_t>(data_size));
        return;
    }
    w.WriteRS(static_cast<std::uint16_t>((data_size >> 15) & 0x7FFF));
    w.WriteRS(static_cast<std::uint16_t>((data_size & 0x7FFF) | 0x8000));
}

void ParseCmc(io::BitReader& br, TableCmcValue* out) {
    out->index = br.ReadBS();
    out->rgb = static_cast<std::uint32_t>(br.ReadBL());
    out->flag = br.ReadRC();
    if (out->flag < 4) {
        if ((out->flag & 1) != 0) {
            out->name = br.ReadTV();
            out->name_trailing_nul = br.LastTvTrailingNul();
        }
        if ((out->flag & 2) != 0) {
            out->book_name = br.ReadTV();
            out->book_name_trailing_nul = br.LastTvTrailingNul();
        }
    }
}

void WriteCmc(WriteCtx& ctx, const TableCmcValue& c) {
    ctx.w->WriteBS(c.index);
    ctx.w->WriteBL(c.rgb);
    ctx.w->WriteRC(c.flag);
    if (c.flag < 4) {
        if ((c.flag & 1) != 0) ctx.Tv(c.name, c.name_trailing_nul);
        if ((c.flag & 2) != 0) ctx.Tv(c.book_name, c.book_name_trailing_nul);
    }
}

void ParseContentFormat(io::BitReader& br, TableContentFormatValue* out) {
    out->property_override_flags = br.ReadBL();
    out->property_flags = br.ReadBL();
    out->value_data_type = br.ReadBL();
    out->value_unit_type = br.ReadBL();
    out->format_string = br.ReadTV();
    out->format_string_trailing_nul = br.LastTvTrailingNul();
    out->rotation = br.ReadBD();
    out->scale = br.ReadBD();
    out->alignment = br.ReadBL();
    ParseCmc(br, &out->content_color);
    out->text_height = br.ReadBD();
}

void WriteContentFormat(WriteCtx& ctx, const TableContentFormatValue& f) {
    ctx.w->WriteBL(f.property_override_flags);
    ctx.w->WriteBL(f.property_flags);
    ctx.w->WriteBL(static_cast<std::uint32_t>(f.value_data_type));
    ctx.w->WriteBL(static_cast<std::uint32_t>(f.value_unit_type));
    ctx.Tv(f.format_string, f.format_string_trailing_nul);
    ctx.w->WriteBD(f.rotation);
    ctx.w->WriteBD(f.scale);
    ctx.w->WriteBL(static_cast<std::uint32_t>(f.alignment));
    WriteCmc(ctx, f.content_color);
    ctx.w->WriteBD(f.text_height);
}

namespace {

bool BorderHasBody(std::uint32_t edge) {
    return edge == 1 || edge == 2 || edge == 4 || edge == 8 || edge == 0x10 || edge == 0x20;
}

}

void ParseCellStyle(io::BitReader& br, TableCellStyleValue* out) {
    out->type = br.ReadBL();
    out->data_flags = br.ReadBS();
    if (out->data_flags == 0) return;
    out->property_override_flags = br.ReadBL();
    out->merge_flags = br.ReadBL();
    ParseCmc(br, &out->background_color);
    out->content_layout = br.ReadBL();
    ParseContentFormat(br, &out->content_format);
    out->margin_flags = br.ReadBS();
    if (out->margin_flags != 0)
        for (int i = 0; i < 6; ++i) out->margins[static_cast<std::size_t>(i)] = br.ReadBD();
    const std::int32_t num_borders = br.ReadBL();
    if (num_borders < 0 || num_borders > 5000) throw io::BitStreamError("TABLE 边框枚越界");
    out->borders.reserve(static_cast<std::size_t>(num_borders));
    for (std::int32_t i = 0; i < num_borders; ++i) {
        TableCellStyleBorderValue b;
        b.edge = br.ReadBL();
        if (BorderHasBody(b.edge)) {
            b.overrides = br.ReadBL();
            b.border_type = br.ReadBL();
            ParseCmc(br, &b.color);
            b.line_weight = br.ReadBL();
            b.is_invisible = br.ReadBL();
            b.double_line_spacing = br.ReadBD();
        }
        out->borders.push_back(std::move(b));
    }
}

void WriteCellStyle(WriteCtx& ctx, const TableCellStyleValue& s) {
    ctx.w->WriteBL(s.type);
    ctx.w->WriteBS(s.data_flags);
    if (s.data_flags == 0) return;
    ctx.w->WriteBL(s.property_override_flags);
    ctx.w->WriteBL(s.merge_flags);
    WriteCmc(ctx, s.background_color);
    ctx.w->WriteBL(s.content_layout);
    WriteContentFormat(ctx, s.content_format);
    ctx.w->WriteBS(s.margin_flags);
    if (s.margin_flags != 0)
        for (int i = 0; i < 6; ++i) ctx.w->WriteBD(s.margins[static_cast<std::size_t>(i)]);
    ctx.w->WriteBL(static_cast<std::uint32_t>(s.borders.size()));
    for (const auto& b : s.borders) {
        ctx.w->WriteBL(b.edge);
        if (BorderHasBody(b.edge)) {
            ctx.w->WriteBL(b.overrides);
            ctx.w->WriteBL(b.border_type);
            WriteCmc(ctx, b.color);
            ctx.w->WriteBL(b.line_weight);
            ctx.w->WriteBL(b.is_invisible);
            ctx.w->WriteBD(b.double_line_spacing);
        }
    }
}

void ParseCustomItems(io::BitReader& br, std::int32_t nd,
                      std::vector<TableCustomItemValue>* out) {
    if (nd < 0 || nd > 5000) throw io::BitStreamError("TABLE 自定义数据枚越界");
    out->reserve(static_cast<std::size_t>(nd));
    for (std::int32_t i = 0; i < nd; ++i) {
        TableCustomItemValue ci;
        ci.name = br.ReadTV();
        ci.name_trailing_nul = br.LastTvTrailingNul();
        ParseCadValue(br, true, &ci.value);
        out->push_back(std::move(ci));
    }
}

void WriteCustomItems(WriteCtx& ctx, const std::vector<TableCustomItemValue>& items) {
    for (const auto& ci : items) {
        ctx.Tv(ci.name, ci.name_trailing_nul);
        WriteCadValue(ctx, true, ci.value);
    }
}

void ParseCadValue(io::BitReader& br, bool r2007_plus, TableCadValue* out) {
    const bool vtrace = std::getenv("DWG_T1090_TABLE_TRACE") != nullptr;
    auto vt = [&](const char* name) {
        if (vtrace) std::fprintf(stderr, "VTRACE %-18s @%lld\n", name,
                                 static_cast<long long>(br.BitPosition()));
    };
    vt("format_flags");
    if (r2007_plus) out->format_flags = br.ReadBL();
    vt("data_type"); out->data_type = br.ReadBL();
    switch (out->data_type) {
        case 0:

            if (out->format_flags == 6 || !r2007_plus) out->long_value = br.ReadBL();
            break;
        case 1:
            out->long_value = br.ReadBL();
            break;
        case 2:
            out->double_value = br.ReadBD();
            break;
        case 4:
        case 0x200: {

            const std::int32_t len = br.ReadBL();
            if (len < 0 || len > 0x200000) throw io::BitStreamError("TABLE 格正文长度越界");
            out->bytes.resize(static_cast<std::size_t>(len));
            for (auto& b : out->bytes) b = br.ReadRC();
            break;
        }
        case 8: {
            const std::int32_t sz = br.ReadBL();
            if (sz < 0 || sz > 0x10000) throw io::BitStreamError("TABLE 日期值长度越界");
            out->bytes.resize(static_cast<std::size_t>(sz));
            for (auto& b : out->bytes) b = br.ReadRC();
            break;
        }
        case 16:
            out->point_count = br.ReadBL();
            if (out->point_count > 0) {
                out->px = br.ReadRD();
                out->py = br.ReadRD();
            }
            break;
        case 32:
            out->point_count = br.ReadBL();
            if (out->point_count > 0) {
                out->px = br.ReadRD();
                out->py = br.ReadRD();
                out->pz = br.ReadRD();
            }
            break;
        case 64:
        default:
            break;
    }
    if (r2007_plus) {
        vt("unit"); out->unit = br.ReadBL();
        vt("value_300"); out->value_300 = br.ReadTV();
        out->value_300_trailing_nul = br.LastTvTrailingNul();
        if (out->unit != 12) {
            vt("value_302"); out->value_302 = br.ReadTV();
            out->value_302_trailing_nul = br.LastTvTrailingNul();
        }
    }
}

void WriteCadValue(WriteCtx& ctx, bool r2007_plus, const TableCadValue& v) {
    const bool vtrace = std::getenv("DWG_T1090_TABLE_WTRACE") != nullptr;
    auto vt = [&](const char* name) {
        if (vtrace) std::fprintf(stderr, "VWRITE %-18s @%lld\n", name,
                                 static_cast<long long>(ctx.w->BitPosition()));
    };
    vt("format_flags");
    std::uint32_t ff = v.format_flags;

    if (r2007_plus) ctx.w->WriteBL(ff);
    vt("data_type"); ctx.w->WriteBL(static_cast<std::uint32_t>(v.data_type));
    switch (v.data_type) {
        case 0:
            if (ff == 6 || !r2007_plus)
                ctx.w->WriteBL(static_cast<std::uint32_t>(v.long_value));
            break;
        case 1:
            ctx.w->WriteBL(static_cast<std::uint32_t>(v.long_value));
            break;
        case 2:
            ctx.w->WriteBD(v.double_value);
            break;
        case 4:
        case 0x200:
        case 8:
            ctx.w->WriteBL(static_cast<std::uint32_t>(v.bytes.size()));
            for (const auto b : v.bytes) ctx.w->WriteRC(b);
            break;
        case 16:
            ctx.w->WriteBL(v.point_count);
            if (v.point_count > 0) {
                ctx.w->WriteBD(v.px);
                ctx.w->WriteBD(v.py);
            }
            break;
        case 32:
            ctx.w->WriteBL(v.point_count);
            if (v.point_count > 0) {
                ctx.w->WriteBD(v.px);
                ctx.w->WriteBD(v.py);
                ctx.w->WriteBD(v.pz);
            }
            break;
        case 64:
        default:
            break;
    }
    if (r2007_plus) {
        vt("unit"); ctx.w->WriteBL(static_cast<std::uint32_t>(v.unit));
        vt("value_300"); ctx.Tv(v.value_300, v.value_300_trailing_nul);
        if (v.unit != 12) {
            vt("value_302");
            ctx.Tv(v.value_302, v.value_302_trailing_nul);
        }
    }
}

void ParseInsertPrefix(io::BitReader& br, bool thick, TableGeometryValue* out) {
    br.Read3BD(out->ins_x, out->ins_y, out->ins_z);
    out->scale_flag = br.ReadBB();
    switch (out->scale_flag) {
        case 0:
            out->scale_x = br.ReadRD();
            out->scale_y = br.ReadDD(out->scale_x);
            out->scale_z = br.ReadDD(out->scale_x);
            break;
        case 1:
            out->scale_y = br.ReadDD(1.0);
            out->scale_z = br.ReadDD(1.0);
            break;
        case 2:
            out->scale_x = br.ReadRD();
            out->scale_y = out->scale_x;
            out->scale_z = out->scale_x;
            break;
        default:
            out->scale_x = out->scale_y = out->scale_z = 1.0;
            break;
    }
    if (thick) {
        out->rotation = br.ReadBD();
        br.Read3BD(out->normal_x, out->normal_y, out->normal_z);
        out->has_attribs = br.ReadB();
        if (out->has_attribs) out->num_owned = br.ReadBL();
    } else {

        out->rotation_is_zero = br.ReadB();
        out->rotation = out->rotation_is_zero ? 0.0 : br.ReadRD();

        out->normal_default_flag = br.ReadB();
        if (out->normal_default_flag) {
            out->normal_x = 0.0;
            out->normal_y = 0.0;
            out->normal_z = 1.0;
        } else {
            out->normal_x = br.ReadBD();
            out->normal_y = br.ReadBD();
            out->normal_z = br.ReadBD();
        }
        out->has_attribs = br.ReadB();
    }
}

void WriteInsertPrefix(WriteCtx& ctx, bool thick, const TableGeometryValue& g) {
    io::BitWriter& w = *ctx.w;
    w.Write3BD(g.ins_x, g.ins_y, g.ins_z);
    w.WriteBB(g.scale_flag);
    switch (g.scale_flag) {
        case 0:
            w.WriteRD(g.scale_x);
            w.WriteDD(g.scale_y, g.scale_x);
            w.WriteDD(g.scale_z, g.scale_x);
            break;
        case 1:
            w.WriteDD(g.scale_y, 1.0);
            w.WriteDD(g.scale_z, 1.0);
            break;
        case 2:
            w.WriteRD(g.scale_x);
            break;
        default:
            break;
    }
    if (thick) {
        w.WriteBD(g.rotation);
        w.Write3BD(g.normal_x, g.normal_y, g.normal_z);
        w.WriteB(g.has_attribs);
        if (g.has_attribs) w.WriteBL(g.num_owned);
    } else {
        w.WriteB(g.rotation_is_zero);
        if (!g.rotation_is_zero) w.WriteRD(g.rotation);

        w.WriteB(g.normal_default_flag);
        if (!g.normal_default_flag) {
            w.WriteBD(g.normal_x);
            w.WriteBD(g.normal_y);
            w.WriteBD(g.normal_z);
        }
        w.WriteB(g.has_attribs);
    }
}

}

bool TryParseTableFrame(io::BitReader& br, DwgVersion version, TableGeometryValue* out) {
    if (out == nullptr) return false;
    out->thick_form = IsR2010Plus(version);
    out->r2007_plus = IsR2007Plus(version);
    out->r2013_plus = static_cast<std::uint16_t>(version) >=
                      static_cast<std::uint16_t>(DwgVersion::kAc1027);
    try {

        out->has_string_region = out->r2007_plus && br.StringStreamStartBit() > 0;
        const bool ok = out->thick_form ? table_detail::ParseThickTable(br, out)
                                        : table_detail::ParseThinTable(br, out);
        if (!ok) return false;
    } catch (const io::BitStreamError&) {
        return false;
    }
    return true;
}

bool WriteTableFrame(io::BitWriter& w, DwgVersion version, const TableGeometryValue& g,
                     Diagnostics* diags) {

    const bool dst_thick = IsR2010Plus(version);
    const bool dst_r2007_plus = IsR2007Plus(version);
    const bool dst_r2013_plus = static_cast<std::uint16_t>(version) >=
                                static_cast<std::uint16_t>(DwgVersion::kAc1027);
    if (dst_thick != g.thick_form) {

        if (g.thick_form && !dst_thick) {
            TableGeometryValue converted;
            std::string why;
            if (ConvertTableThickToThin(g, version, &converted, &why)) {
                return WriteTableFrame(w, version, converted, diags);
            }
            if (diags != nullptr) {
                diags->Warn("TABLE 厚→薄降版被拒（" + why + "）");
            }
            return false;
        }

        if (!g.thick_form && dst_thick) {
            TableGeometryValue converted;
            std::string why;
            if (ConvertTableThinToThick(g, version, &converted, &why)) {
                return WriteTableFrame(w, version, converted, diags);
            }
            if (diags != nullptr) {
                diags->Warn("TABLE 薄→厚升档被拒（" + why + "）");
            }
            return false;
        }

        if (diags != nullptr) {
            diags->Warn("TABLE 写出被拒：目标形制与值形制不符");
        }
        return false;
    }

    TableGeometryValue gwork = g;
    const bool cross_pre2007_to_r2007 = dst_r2007_plus && !g.r2007_plus && !g.thick_form;
    if (cross_pre2007_to_r2007) {
        for (auto& c : gwork.thin.cells) {
            if (c.type == 1 && c.value.value_300.empty()) {
                c.value.value_300 = c.text;
                c.value.value_300_trailing_nul = c.text_trailing_nul;
            }
        }
    }

    const bool cross_r2007_to_pre2007 = !dst_r2007_plus && g.r2007_plus && !g.thick_form;
    if (cross_r2007_to_pre2007) {
        for (auto& c : gwork.thin.cells) {
            if (c.type == 1 && c.text.empty()) {
                c.text = c.value.value_300;
                c.text_trailing_nul = c.value.value_300_trailing_nul;
            }
        }
    }
    std::vector<std::pair<std::string, bool>> strings;
    table_detail::WriteCtx ctx;
    ctx.w = &w;
    ctx.diags = diags;
    ctx.r2013_plus = dst_r2013_plus;
    const bool central = dst_r2007_plus && (gwork.has_string_region || cross_pre2007_to_r2007);
    if (central)
        ctx.strings = &strings;
    else if (dst_r2007_plus)
        ctx.tu_inline = true;

    if (dst_thick)
        table_detail::WriteThickTable(ctx, gwork, dst_r2013_plus);
    else
        table_detail::WriteThinTable(ctx, gwork, dst_r2007_plus);

    if (central) {
        const std::int64_t cs = w.BitPosition();
        for (const auto& [v, nul] : strings) table_detail::WriteTvTu(w, v, nul);
        table_detail::WriteStringStreamSize(w, static_cast<std::uint32_t>(w.BitPosition() - cs));
        w.WriteB(true);
    }
    return true;
}

}
