#include "dwg/core/objects/text_geometry_codec.hpp"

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

void WriteStringRegion(io::BitWriter& w, const std::string* const* texts,
                       const bool* nuls, std::size_t count) {
    const std::int64_t cs = w.BitPosition();
    for (std::size_t i = 0; i < count; ++i) WriteTvTu(w, *texts[i], nuls[i]);
    WriteStringStreamSize(w, static_cast<std::uint32_t>(w.BitPosition() - cs));
    w.WriteB(true);
}

void WriteTextBodyMain(io::BitWriter& w, DwgVersion version, const TextGeometry& g,
                       Diagnostics* diags) {
    w.WriteRC(g.data_flags);
    if ((g.data_flags & 0x01) == 0) w.WriteRD(g.elevation);
    w.WriteRD(g.insertion_x);
    w.WriteRD(g.insertion_y);
    if ((g.data_flags & 0x02) == 0) {
        w.WriteDD(g.alignment_x, g.insertion_x);
        w.WriteDD(g.alignment_y, g.insertion_y);
    }
    w.WriteBE(g.extrusion.x, g.extrusion.y, g.extrusion.z);
    w.WriteBT(g.thickness);
    if ((g.data_flags & 0x04) == 0) w.WriteRD(g.oblique);
    if ((g.data_flags & 0x08) == 0) w.WriteRD(g.rotation);
    w.WriteRD(g.height);
    if ((g.data_flags & 0x10) == 0) w.WriteRD(g.width_factor);
    if (!IsR2007Plus(version)) WriteTvCodepage(w, g.value, g.value_trailing_nul, diags);
    if ((g.data_flags & 0x20) == 0) w.WriteBS(g.gen);
    if ((g.data_flags & 0x40) == 0) w.WriteBS(g.halign);
    if ((g.data_flags & 0x80) == 0) w.WriteBS(g.valign);
}

void WriteAttribTailPlain(io::BitWriter& w, DwgVersion version, bool is_attdef,
                          const AttribTailGeometry& t) {
    if (IsR2010Plus(version)) w.WriteRC(t.locked_in_block);
    if (version >= DwgVersion::kAc1032) w.WriteRC(t.mtext_type);
    w.WriteBS(t.field_length);
    w.WriteRC(t.flags);
    if (IsR2007Plus(version)) w.WriteB(t.lock_position);
    if (IsR2010Plus(version) && is_attdef) w.WriteRC(t.keep_duplicate);
}

}

bool TryParseTextFrame(io::BitReader& br, io::BitReader* strings, TextGeometry* out) {
    if (out == nullptr) return false;
    try {
        out->data_flags = br.ReadRC();
        out->elevation = 0.0;
        if ((out->data_flags & 0x01) == 0) out->elevation = br.ReadRD();
        out->insertion_x = 0.0;
        out->insertion_y = 0.0;
        br.Read2RD(out->insertion_x, out->insertion_y);
        out->alignment_x = out->insertion_x;
        out->alignment_y = out->insertion_y;
        if ((out->data_flags & 0x02) == 0) {
            br.Read2DD(out->insertion_x, out->insertion_y, out->alignment_x, out->alignment_y);
        }
        double ex = 0.0, ey = 0.0, ez = 1.0;
        br.ReadBE(ex, ey, ez);
        out->extrusion = Vec3{ex, ey, ez};
        out->thickness = br.ReadBT();
        out->oblique = 0.0;
        if ((out->data_flags & 0x04) == 0) out->oblique = br.ReadRD();
        out->rotation = 0.0;
        if ((out->data_flags & 0x08) == 0) out->rotation = br.ReadRD();
        out->height = br.ReadRD();
        out->width_factor = 1.0;
        if ((out->data_flags & 0x10) == 0) out->width_factor = br.ReadRD();
        if (strings != nullptr) {
            if (!TryReadTuString(*strings, &out->value, &out->value_trailing_nul)) return false;
        } else {
            ReadTvCodepage(br, &out->value, &out->value_trailing_nul);
        }
        out->gen = 0;
        if ((out->data_flags & 0x20) == 0) out->gen = br.ReadBS();
        out->halign = 0;
        if ((out->data_flags & 0x40) == 0) out->halign = br.ReadBS();
        out->valign = 0;
        if ((out->data_flags & 0x80) == 0) out->valign = br.ReadBS();
    } catch (const io::BitStreamError&) {
        return false;
    }
    return true;
}

bool TryParseAttribFrame(io::BitReader& br, io::BitReader* strings, DwgVersion version,
                         bool is_attdef, TextGeometry* out, AttribTailGeometry* tail) {
    if (out == nullptr || tail == nullptr) return false;
    if (!TryParseTextFrame(br, strings, out)) return false;
    try {
        if (strings != nullptr) {
            if (!TryReadTuString(*strings, &tail->tag, &tail->tag_trailing_nul)) return false;
        } else {
            ReadTvCodepage(br, &tail->tag, &tail->tag_trailing_nul);
        }
        if (IsR2010Plus(version)) tail->locked_in_block = br.ReadRC();
        if (version >= DwgVersion::kAc1032) tail->mtext_type = br.ReadRC();
        tail->field_length = br.ReadBS();
        tail->flags = br.ReadRC();
        if (IsR2007Plus(version)) tail->lock_position = br.ReadB();
        if (IsR2010Plus(version) && is_attdef) tail->keep_duplicate = br.ReadRC();
        if (is_attdef) {
            if (strings != nullptr) {
                if (!TryReadTuString(*strings, &tail->prompt, &tail->prompt_trailing_nul)) {
                    return false;
                }
            } else {
                ReadTvCodepage(br, &tail->prompt, &tail->prompt_trailing_nul);
            }
        }
    } catch (const io::BitStreamError&) {
        return false;
    }
    return true;
}

void WriteTextFrame(io::BitWriter& w, DwgVersion version, const TextGeometry& g,
                    Diagnostics* diags) {
    WriteTextBodyMain(w, version, g, diags);
    if (IsR2007Plus(version)) {
        const std::string* texts[] = {&g.value};
        const bool nuls[] = {g.value_trailing_nul};
        WriteStringRegion(w, texts, nuls, 1);
    }
}

void WriteAttribFrame(io::BitWriter& w, DwgVersion version, bool is_attdef,
                      const TextGeometry& g, const AttribTailGeometry& tail,
                      Diagnostics* diags) {
    WriteTextBodyMain(w, version, g, diags);
    if (!IsR2007Plus(version)) WriteTvCodepage(w, tail.tag, tail.tag_trailing_nul, diags);
    WriteAttribTailPlain(w, version, is_attdef, tail);
    if (is_attdef && !IsR2007Plus(version)) {
        WriteTvCodepage(w, tail.prompt, tail.prompt_trailing_nul, diags);
    }
    if (IsR2007Plus(version)) {
        if (is_attdef) {
            const std::string* texts[] = {&g.value, &tail.tag, &tail.prompt};
            const bool nuls[] = {g.value_trailing_nul, tail.tag_trailing_nul,
                                 tail.prompt_trailing_nul};
            WriteStringRegion(w, texts, nuls, 3);
        } else {
            const std::string* texts[] = {&g.value, &tail.tag};
            const bool nuls[] = {g.value_trailing_nul, tail.tag_trailing_nul};
            WriteStringRegion(w, texts, nuls, 2);
        }
    }
}

}
