#include "dwg/core/objects/dimension_geometry_codec.hpp"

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

void WriteStringRegion1(io::BitWriter& w, const std::string& text, bool trailing_nul) {
    const std::int64_t cs = w.BitPosition();
    WriteTvTu(w, text, trailing_nul);
    WriteStringStreamSize(w, static_cast<std::uint32_t>(w.BitPosition() - cs));
    w.WriteB(true);
}

constexpr std::int16_t kOrdinate = 0x14;
constexpr std::int16_t kLinear = 0x15;
constexpr std::int16_t kAligned = 0x16;
constexpr std::int16_t kAng3pt = 0x17;
constexpr std::int16_t kAng2ln = 0x18;
constexpr std::int16_t kRadial = 0x19;
constexpr std::int16_t kDiametric = 0x1A;

bool IsDimensionType(std::int16_t type_code) noexcept {
    return type_code >= kOrdinate && type_code <= kDiametric;
}

}

bool TryParseDimensionFrame(io::BitReader& br, io::BitReader* strings, DwgVersion version,
                            std::int16_t type_code, DimensionGeometry* out) {
    if (out == nullptr || !IsDimensionType(type_code)) return false;
    try {

        if (IsR2010Plus(version)) out->class_version = br.ReadRC();
        double ex = 0.0, ey = 0.0, ez = 1.0;
        br.Read3BD(ex, ey, ez);
        out->extrusion = Vec3{ex, ey, ez};
        br.Read2RD(out->text_midpt_x, out->text_midpt_y);
        out->elevation = br.ReadBD();
        out->text_flags = br.ReadRC();
        if (strings != nullptr) {
            out->has_string_region = true;
            if (!TryReadTuString(*strings, &out->user_text, &out->user_text_trailing_nul)) {
                return false;
            }
        } else {
            out->has_string_region = false;
            out->user_text = br.ReadTV();
            out->user_text_trailing_nul = br.LastTvTrailingNul();
        }
        out->text_rotation = br.ReadBD();
        out->horiz_dir = br.ReadBD();
        double sx = 0.0, sy = 0.0, sz = 0.0;
        br.Read3BD(sx, sy, sz);
        out->ins_scale = Vec3{sx, sy, sz};
        out->ins_rotation = br.ReadBD();
        out->attachment = br.ReadBS();
        out->lspace_style = br.ReadBS();
        out->lspace_factor = br.ReadBD();
        out->act_measurement = br.ReadBD();
        if (IsR2007Plus(version)) {
            out->unknown_bit = br.ReadB();
            out->flip_arrow1 = br.ReadB();
            out->flip_arrow2 = br.ReadB();
        }
        br.Read2RD(out->clone_ins_pt_x, out->clone_ins_pt_y);

        out->points.clear();
        out->oblique = 0.0;
        out->dim_rotation = 0.0;
        out->leader_length = 0.0;
        out->ordinate_flag = 0;
        auto add3 = [&]() {
            double x = 0.0, y = 0.0, z = 0.0;
            br.Read3BD(x, y, z);
            out->points.push_back(Vec3{x, y, z});
        };
        switch (type_code) {
            case kLinear:
                add3(); add3(); add3();
                out->oblique = br.ReadBD();
                out->dim_rotation = br.ReadBD();
                break;
            case kAligned:
                add3(); add3(); add3();
                out->oblique = br.ReadBD();
                break;
            case kRadial:
                add3(); add3();
                out->leader_length = br.ReadBD();
                break;
            case kDiametric:
                add3(); add3();
                out->leader_length = br.ReadBD();
                break;
            case kAng3pt:
                add3(); add3(); add3(); add3();
                break;
            case kAng2ln: {
                double x = 0.0, y = 0.0;
                br.Read2RD(x, y);
                out->points.push_back(Vec3{x, y, 0.0});
                add3(); add3(); add3(); add3();
                break;
            }
            case kOrdinate:
                add3(); add3(); add3();
                out->ordinate_flag = br.ReadRC();
                break;
            default:
                return false;
        }
    } catch (const io::BitStreamError&) {
        return false;
    }
    return true;
}

void WriteDimensionFrame(io::BitWriter& w, DwgVersion version, std::int16_t type_code,
                         const DimensionGeometry& g, Diagnostics* diags) {
    const bool r2007 = IsR2007Plus(version);

    if (IsR2010Plus(version)) w.WriteRC(g.class_version);
    w.Write3BD(g.extrusion.x, g.extrusion.y, g.extrusion.z);
    w.WriteRD(g.text_midpt_x);
    w.WriteRD(g.text_midpt_y);
    w.WriteBD(g.elevation);
    w.WriteRC(g.text_flags);
    if (!r2007) {
        WriteTvCodepage(w, g.user_text, g.user_text_trailing_nul, diags);
    } else if (!g.has_string_region) {

        WriteTvTu(w, g.user_text, g.user_text_trailing_nul);
    }
    w.WriteBD(g.text_rotation);
    w.WriteBD(g.horiz_dir);
    w.Write3BD(g.ins_scale.x, g.ins_scale.y, g.ins_scale.z);
    w.WriteBD(g.ins_rotation);
    w.WriteBS(g.attachment);
    w.WriteBS(g.lspace_style);
    w.WriteBD(g.lspace_factor);
    w.WriteBD(g.act_measurement);
    if (r2007) {
        w.WriteB(g.unknown_bit);
        w.WriteB(g.flip_arrow1);
        w.WriteB(g.flip_arrow2);
    }
    w.WriteRD(g.clone_ins_pt_x);
    w.WriteRD(g.clone_ins_pt_y);

    auto put3 = [&](std::size_t i) {
        const Vec3& p = g.points[i];
        w.Write3BD(p.x, p.y, p.z);
    };
    switch (type_code) {
        case kLinear:
            put3(0); put3(1); put3(2);
            w.WriteBD(g.oblique);
            w.WriteBD(g.dim_rotation);
            break;
        case kAligned:
            put3(0); put3(1); put3(2);
            w.WriteBD(g.oblique);
            break;
        case kRadial:
        case kDiametric:
            put3(0); put3(1);
            w.WriteBD(g.leader_length);
            break;
        case kAng3pt:
            put3(0); put3(1); put3(2); put3(3);
            break;
        case kAng2ln:
            w.WriteRD(g.points[0].x);
            w.WriteRD(g.points[0].y);
            put3(1); put3(2); put3(3); put3(4);
            break;
        case kOrdinate:
            put3(0); put3(1); put3(2);
            w.WriteRC(g.ordinate_flag);
            break;
        default:
            break;
    }

    if (r2007 && g.has_string_region) {
        WriteStringRegion1(w, g.user_text, g.user_text_trailing_nul);
    }
}

}
