#include "dwg/core/objects/mtext_geometry_codec.hpp"

#include <utility>
#include <vector>

#include "tv_codepage.hpp"

namespace dwg::core::objects {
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

void AppendUtf8(std::string& out, std::uint32_t cp) {
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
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

std::string Utf16UnitsToUtf8(const std::vector<std::uint16_t>& units) {
    std::string out;
    for (std::size_t i = 0; i < units.size(); ++i) {
        const std::uint16_t c = units[i];
        if (c == 0) continue;
        if (c >= 0xD800 && c <= 0xDBFF) {
            if (i + 1 < units.size()) {
                const std::uint16_t c2 = units[++i];
                if (c2 >= 0xDC00 && c2 <= 0xDFFF) {
                    AppendUtf8(out, 0x10000u + ((static_cast<std::uint32_t>(c) - 0xD800u) << 10) +
                                        (static_cast<std::uint32_t>(c2) - 0xDC00u));
                } else {
                    AppendUtf8(out, 0xFFFD);
                    if (c2 != 0 && !(c2 >= 0xD800 && c2 <= 0xDFFF)) AppendUtf8(out, c2);
                }
            } else {
                AppendUtf8(out, 0xFFFD);
            }
            continue;
        }
        if (c >= 0xDC00 && c <= 0xDFFF) {
            AppendUtf8(out, 0xFFFD);
            continue;
        }
        AppendUtf8(out, c);
    }
    return out;
}

bool TryReadTuString(io::BitReader& s, std::string* value, bool* trailing_nul) {
    const std::int16_t len = s.ReadBS();
    if (len < 0) return false;
    if (len == 0) {
        value->clear();
        *trailing_nul = false;
        return true;
    }
    if (static_cast<std::size_t>(len) > s.BytesRemaining() / 2) return false;
    std::vector<std::uint16_t> units(static_cast<std::size_t>(len));
    for (std::int16_t i = 0; i < len; ++i) units[static_cast<std::size_t>(i)] = s.ReadRS();
    *trailing_nul = units.back() == 0;
    *value = Utf16UnitsToUtf8(units);
    return true;
}

void ReadTvCodepage(io::BitReader& br, std::string* value, bool* trailing_nul) {
    *value = br.ReadTV();
    *trailing_nul = br.LastTvTrailingNul();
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

bool TryReadMTextCmc(io::BitReader& br, io::BitReader* strings, MTextCmcColor* c) {
    const std::uint16_t raw = static_cast<std::uint16_t>(br.ReadBS());
    c->raw = raw;
    const unsigned flags = (raw >> 8) & 0xFF;
    if ((flags & 0x20) != 0) c->alpha = static_cast<std::uint32_t>(br.ReadBL());
    if ((flags & 0x40) != 0) {
        const io::HandleReference h = br.ReadHandle();
        c->has_handle = true;
        c->handle_code = h.code;
        c->handle_value = h.value;
    } else if ((flags & 0x80) != 0) {
        c->has_true_color = true;
        c->true_color = static_cast<std::uint32_t>(br.ReadBL());
    }
    if ((flags & 0x41) == 0x41) {
        if (strings != nullptr) {
            if (!TryReadTuString(*strings, &c->color_name, &c->color_name_trailing_nul)) {
                return false;
            }
        } else {
            ReadTvCodepage(br, &c->color_name, &c->color_name_trailing_nul);
        }
    }
    if ((flags & 0x42) == 0x42) {
        if (strings != nullptr) {
            if (!TryReadTuString(*strings, &c->book_name, &c->book_name_trailing_nul)) {
                return false;
            }
        } else {
            ReadTvCodepage(br, &c->book_name, &c->book_name_trailing_nul);
        }
    }
    return true;
}

void WriteMTextCmc(io::BitWriter& w, const MTextCmcColor& c, bool r2007,
                   std::vector<std::pair<std::string, bool>>* strings_out,
                   Diagnostics* diags) {
    w.WriteBS(static_cast<std::int16_t>(c.raw));
    const unsigned flags = (c.raw >> 8) & 0xFF;
    if ((flags & 0x20) != 0) w.WriteBL(c.alpha);
    if ((flags & 0x40) != 0) {
        w.WriteHandleRef(c.handle_code, c.handle_value);
    } else if ((flags & 0x80) != 0) {
        w.WriteBL(c.true_color);
    }
    if ((flags & 0x41) == 0x41) {
        if (r2007) strings_out->emplace_back(c.color_name, c.color_name_trailing_nul);
        else WriteTvCodepage(w, c.color_name, c.color_name_trailing_nul, diags);
    }
    if ((flags & 0x42) == 0x42) {
        if (r2007) strings_out->emplace_back(c.book_name, c.book_name_trailing_nul);
        else WriteTvCodepage(w, c.book_name, c.book_name_trailing_nul, diags);
    }
}

}

bool TryParseMTextFrame(io::BitReader& br, io::BitReader* strings, DwgVersion version,
                        MTextGeometry* out, std::int64_t tail_end_bit) {
    if (out == nullptr) return false;
    try {
        double x = 0.0, y = 0.0, z = 0.0;
        br.Read3BD(x, y, z);
        out->insertion = Vec3{x, y, z};
        br.Read3BD(x, y, z);
        out->extrusion = Vec3{x, y, z};
        br.Read3BD(x, y, z);
        out->x_axis_dir = Vec3{x, y, z};
        out->rect_width = br.ReadBD();
        if (IsR2007Plus(version)) out->rect_height = br.ReadBD();
        out->text_height = br.ReadBD();
        out->attachment = br.ReadBS();
        out->flow_dir = br.ReadBS();
        out->extents_height = br.ReadBD();
        out->extents_width = br.ReadBD();
        if (strings != nullptr) {
            if (!TryReadTuString(*strings, &out->value, &out->value_trailing_nul)) {
                return false;
            }
        } else {
            ReadTvCodepage(br, &out->value, &out->value_trailing_nul);
        }
        if (version >= DwgVersion::kAc1015) {
            out->ls_style = br.ReadBS();
            out->ls_factor = br.ReadBD();
            out->ls_unknown_b0 = br.ReadB() ? 1 : 0;
        }
        if (version >= DwgVersion::kAc1018) {
            out->bg_fill_short_form = br.ReadB();
            out->bg_fill_flag = out->bg_fill_short_form ? 0 : br.ReadBL();
            if ((out->bg_fill_flag & 1) != 0) {
                out->bg_fill_present = true;
                out->bg_fill_scale = static_cast<std::uint32_t>(br.ReadBL());
                if (!TryReadMTextCmc(br, strings, &out->bg_fill_color)) return false;
                out->bg_fill_trans = static_cast<std::uint32_t>(br.ReadBL());
            }
        }

        const std::int64_t tail_cur = br.BitPosition();
        if (tail_end_bit < tail_cur || tail_end_bit - tail_cur > (1 << 20)) return false;
        out->tail_raw_bits = tail_end_bit - tail_cur;
        out->tail_raw.assign(static_cast<std::size_t>((out->tail_raw_bits + 7) / 8), 0);
        for (std::int64_t i = 0; i < out->tail_raw_bits; ++i) {
            if (br.ReadB()) {
                out->tail_raw[static_cast<std::size_t>(i >> 3)] |=
                    static_cast<std::uint8_t>(0x80u >> (i & 7));
            }
        }
    } catch (const io::BitStreamError&) {
        return false;
    }
    return true;
}

void WriteMTextFrame(io::BitWriter& w, DwgVersion src_version, DwgVersion dst_version,
                     const MTextGeometry& g, Diagnostics* diags) {
    const DwgVersion version = dst_version;
    const bool r2007 = IsR2007Plus(version);
    std::vector<std::pair<std::string, bool>> strings;

    w.Write3BD(g.insertion.x, g.insertion.y, g.insertion.z);
    w.Write3BD(g.extrusion.x, g.extrusion.y, g.extrusion.z);
    w.Write3BD(g.x_axis_dir.x, g.x_axis_dir.y, g.x_axis_dir.z);
    w.WriteBD(g.rect_width);
    if (r2007) w.WriteBD(g.rect_height);
    w.WriteBD(g.text_height);
    w.WriteBS(g.attachment);
    w.WriteBS(g.flow_dir);
    w.WriteBD(g.extents_height);
    w.WriteBD(g.extents_width);
    if (r2007) {
        strings.emplace_back(g.value, g.value_trailing_nul);
    } else {
        WriteTvCodepage(w, g.value, g.value_trailing_nul, diags);
    }
    if (version >= DwgVersion::kAc1015) {
        w.WriteBS(g.ls_style);
        w.WriteBD(g.ls_factor);
        w.WriteB(g.ls_unknown_b0 != 0);
    }
    if (version >= DwgVersion::kAc1018) {
        if (g.bg_fill_short_form) {
            w.WriteB(true);
        } else {
            w.WriteB(false);
            w.WriteBL(static_cast<std::uint32_t>(g.bg_fill_flag));
        }
        if ((g.bg_fill_flag & 1) != 0) {
            w.WriteBL(g.bg_fill_scale);
            WriteMTextCmc(w, g.bg_fill_color, r2007, &strings, diags);
            w.WriteBL(g.bg_fill_trans);
        }
    }

    const bool dst_has_tail = dst_version >= DwgVersion::kAc1018;
    if (src_version == dst_version) {

        for (std::int64_t i = 0; i < g.tail_raw_bits; ++i) {
            w.WriteB((g.tail_raw[static_cast<std::size_t>(i >> 3)] >> (7 - (i & 7))) & 1);
        }
    } else if (dst_has_tail) {
        if (dst_version >= DwgVersion::kAc1032) {

            w.WriteB(false);
            w.WriteB(false);
        } else {

            w.WriteB(false);
        }
    }
    if (r2007) {

        const std::int64_t cs = w.BitPosition();
        for (const auto& [v, nul] : strings) WriteTvTu(w, v, nul);
        WriteStringStreamSize(w, static_cast<std::uint32_t>(w.BitPosition() - cs));
        w.WriteB(true);
    }
}

}
