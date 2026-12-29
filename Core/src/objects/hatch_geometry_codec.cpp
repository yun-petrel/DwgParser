#include "dwg/core/objects/hatch_geometry_codec.hpp"

#include "dwg/core/io/bit_reader.hpp"
#include "string_region_writer.hpp"
#include "tv_codepage.hpp"

namespace dwg::core::objects {
namespace {

using io::BitReader;
using io::BitWriter;

[[nodiscard]] bool StringsInline(DwgVersion v) {
    return static_cast<std::uint16_t>(v) < static_cast<std::uint16_t>(DwgVersion::kAc1021);
}

HatchRawTv ReadRawTv(BitReader& br) {
    HatchRawTv tv;
    tv.len = br.ReadBS();
    if (tv.len > 0) {
        tv.bytes.resize(static_cast<std::size_t>(tv.len));
        for (auto& b : tv.bytes) b = br.ReadRC();
    }
    return tv;
}

void WriteRawTv(BitWriter& w, const HatchRawTv& tv) {
    w.WriteBS(tv.len);
    for (const auto b : tv.bytes) w.WriteRC(b);
}

void ReadInlineString(BitReader& br, HatchStringBits* out) {
    out->raw = ReadRawTv(br);
    out->trailing_nul = !out->raw.bytes.empty() && out->raw.bytes.back() == 0;
    out->value = br.DecodeCodePageBytes(out->raw.bytes);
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

bool ReadTuString(BitReader& s, HatchStringBits* out) {
    const std::int16_t len = s.ReadBS();
    if (len < 0) return false;
    out->raw = HatchRawTv{};
    out->trailing_nul = false;
    out->value.clear();
    if (len == 0) return true;
    if (static_cast<std::size_t>(len) > s.BytesRemaining() / 2) return false;
    std::vector<std::uint16_t> units(static_cast<std::size_t>(len));
    for (std::int16_t i = 0; i < len; ++i) units[static_cast<std::size_t>(i)] = s.ReadRS();
    out->trailing_nul = units.back() == 0;
    out->value = Utf16UnitsToUtf8(units);
    return true;
}

void WriteString(BitWriter& w, bool dst_inline, bool source_stream,
                 const HatchStringBits& s, std::vector<std::string>* central,
                 Diagnostics* diags) {
    if (dst_inline) {
        if (source_stream) {
            WriteTvCodepage(w, s.value, s.trailing_nul, diags);
        } else {
            WriteRawTv(w, s.raw);
        }
    } else if (central != nullptr) {
        central->push_back(s.value);
    }
}

HatchCmcBits ReadCmc(BitReader& br, BitReader* strings, bool strings_inline,
                     bool tu_inline, bool* ok) {
    HatchCmcBits cmc;
    cmc.index = br.ReadBS();
    cmc.rgb = br.ReadBL();
    cmc.flag = br.ReadRC();
    if (cmc.flag < 4) {
        if ((cmc.flag & 1) != 0) {
            if (strings != nullptr) {
                if (!ReadTuString(*strings, &cmc.name)) *ok = false;
            } else if (tu_inline) {
                cmc.name.value = br.ReadTV();
                cmc.name.trailing_nul = br.LastTvTrailingNul();
            } else {
                ReadInlineString(br, &cmc.name);
            }
        }
        if ((cmc.flag & 2) != 0) {
            if (strings != nullptr) {
                if (!ReadTuString(*strings, &cmc.book)) *ok = false;
            } else if (tu_inline) {
                cmc.book.value = br.ReadTV();
                cmc.book.trailing_nul = br.LastTvTrailingNul();
            } else {
                ReadInlineString(br, &cmc.book);
            }
        }
    }
    return cmc;
}

void WriteCmc(BitWriter& w, bool dst_inline, bool source_stream, const HatchCmcBits& cmc,
              std::vector<std::string>* central, Diagnostics* diags) {
    w.WriteBS(cmc.index);
    w.WriteBL(static_cast<std::uint32_t>(cmc.rgb));
    w.WriteRC(cmc.flag);
    if (cmc.flag < 4) {
        if ((cmc.flag & 1) != 0) WriteString(w, dst_inline, source_stream, cmc.name, central, diags);
        if ((cmc.flag & 2) != 0) WriteString(w, dst_inline, source_stream, cmc.book, central, diags);
    }
}

bool ReadSplineBits(BitReader& br, bool has_fitpoints, HatchSplineBits* out) {
    out->degree = br.ReadBL();
    out->rational = br.ReadB();
    out->periodic = br.ReadB();
    const auto num_knots = br.ReadBL();
    const auto num_ctrl = br.ReadBL();
    if (num_knots < 0 || num_knots > 100000 || num_ctrl < 0 || num_ctrl > 100000)
        return false;
    out->knots.resize(static_cast<std::size_t>(num_knots));
    for (auto& k : out->knots) k = br.ReadBD();
    out->control_points.resize(static_cast<std::size_t>(num_ctrl));
    out->weights.assign(static_cast<std::size_t>(num_ctrl), 0.0);
    for (std::int32_t k = 0; k < num_ctrl; ++k) {
        double x = 0.0, y = 0.0;
        br.Read2RD(x, y);
        out->control_points[static_cast<std::size_t>(k)] = Vec2{x, y};
        if (out->rational) out->weights[static_cast<std::size_t>(k)] = br.ReadBD();
    }
    if (has_fitpoints) {
        const auto num_fit = br.ReadBL();
        if (num_fit < 0 || num_fit > 100000) return false;
        out->fit_points.resize(static_cast<std::size_t>(num_fit));
        for (std::int32_t k = 0; k < num_fit; ++k) {
            double x = 0.0, y = 0.0;
            br.Read2RD(x, y);
            out->fit_points[static_cast<std::size_t>(k)] = Vec2{x, y};
        }
        if (num_fit > 0) {
            double sx = 0.0, sy = 0.0, ex = 0.0, ey = 0.0;
            br.Read2RD(sx, sy);
            br.Read2RD(ex, ey);
            out->has_fit_tangents = true;
            out->start_tangent = Vec2{sx, sy};
            out->end_tangent = Vec2{ex, ey};
        }
    }
    return true;
}

void WriteSplineBits(BitWriter& w, bool has_fitpoints, const HatchSplineBits& s) {
    w.WriteBL(static_cast<std::uint32_t>(s.degree));
    w.WriteB(s.rational);
    w.WriteB(s.periodic);
    w.WriteBL(static_cast<std::uint32_t>(s.knots.size()));
    w.WriteBL(static_cast<std::uint32_t>(s.control_points.size()));
    for (const auto k : s.knots) w.WriteBD(k);
    for (std::size_t i = 0; i < s.control_points.size(); ++i) {
        w.WriteRD(s.control_points[i].x);
        w.WriteRD(s.control_points[i].y);
        if (s.rational) w.WriteBD(s.weights[i]);
    }
    if (has_fitpoints) {
        w.WriteBL(static_cast<std::uint32_t>(s.fit_points.size()));
        for (const auto& p : s.fit_points) {
            w.WriteRD(p.x);
            w.WriteRD(p.y);
        }
        if (!s.fit_points.empty()) {
            w.WriteRD(s.start_tangent.x);
            w.WriteRD(s.start_tangent.y);
            w.WriteRD(s.end_tangent.x);
            w.WriteRD(s.end_tangent.y);
        }
    }
}

bool ReadPathBits(BitReader& br, bool has_fitpoints, HatchPathBits* out) {
    out->flag = static_cast<std::uint32_t>(br.ReadBL());
    if ((out->flag & 2) == 0) {

        const auto num_segs = br.ReadBL();
        if (num_segs < 0 || num_segs > 100000) return false;
        out->segments.resize(static_cast<std::size_t>(num_segs));
        for (auto& seg : out->segments) {
            seg.curve_type = br.ReadRC();
            switch (seg.curve_type) {
                case 1: {
                    double x1 = 0.0, y1 = 0.0, x2 = 0.0, y2 = 0.0;
                    br.Read2RD(x1, y1);
                    br.Read2RD(x2, y2);
                    seg.p1 = Vec2{x1, y1};
                    seg.p2 = Vec2{x2, y2};
                    break;
                }
                case 2: {
                    double cx = 0.0, cy = 0.0;
                    br.Read2RD(cx, cy);
                    seg.center = Vec2{cx, cy};
                    seg.radius = br.ReadBD();
                    seg.start_angle = br.ReadBD();
                    seg.end_angle = br.ReadBD();
                    seg.is_ccw = br.ReadB();
                    break;
                }
                case 3: {
                    double cx = 0.0, cy = 0.0, ex = 0.0, ey = 0.0;
                    br.Read2RD(cx, cy);
                    br.Read2RD(ex, ey);
                    seg.center = Vec2{cx, cy};
                    seg.major_axis = Vec2{ex, ey};
                    seg.ratio = br.ReadBD();
                    seg.start_angle = br.ReadBD();
                    seg.end_angle = br.ReadBD();
                    seg.is_ccw = br.ReadB();
                    break;
                }
                case 4:
                    seg.spline = std::make_shared<HatchSplineBits>();
                    if (!ReadSplineBits(br, has_fitpoints, seg.spline.get())) return false;
                    break;
                default:
                    return false;
            }
        }

        const auto boundary = br.ReadBL();
        if (boundary < 0 || boundary > 10000) return false;
        out->boundary_handle_count = boundary;
    } else {

        out->is_polyline_path = true;
        out->bulges_present = br.ReadB();
        out->closed = br.ReadB();
        const auto num_pts = br.ReadBL();
        if (num_pts < 0 || num_pts > 100000) return false;
        out->polyline_points.resize(static_cast<std::size_t>(num_pts));
        if (out->bulges_present) out->bulges.resize(static_cast<std::size_t>(num_pts), 0.0);
        for (std::int32_t k = 0; k < num_pts; ++k) {
            double x = 0.0, y = 0.0;
            br.Read2RD(x, y);
            out->polyline_points[static_cast<std::size_t>(k)] = Vec2{x, y};
            if (out->bulges_present) {
                out->bulges[static_cast<std::size_t>(k)] = br.ReadBD();
            }
        }
        const auto boundary = br.ReadBL();
        if (boundary < 0 || boundary > 10000) return false;
        out->boundary_handle_count = boundary;
    }
    return true;
}

void WritePathBits(BitWriter& w, bool has_fitpoints, const HatchPathBits& p) {
    w.WriteBL(p.flag);
    if ((p.flag & 2) == 0) {
        w.WriteBL(static_cast<std::uint32_t>(p.segments.size()));
        for (const auto& seg : p.segments) {
            w.WriteRC(seg.curve_type);
            switch (seg.curve_type) {
                case 1:
                    w.WriteRD(seg.p1.x);
                    w.WriteRD(seg.p1.y);
                    w.WriteRD(seg.p2.x);
                    w.WriteRD(seg.p2.y);
                    break;
                case 2:
                    w.WriteRD(seg.center.x);
                    w.WriteRD(seg.center.y);
                    w.WriteBD(seg.radius);
                    w.WriteBD(seg.start_angle);
                    w.WriteBD(seg.end_angle);
                    w.WriteB(seg.is_ccw);
                    break;
                case 3:
                    w.WriteRD(seg.center.x);
                    w.WriteRD(seg.center.y);
                    w.WriteRD(seg.major_axis.x);
                    w.WriteRD(seg.major_axis.y);
                    w.WriteBD(seg.ratio);
                    w.WriteBD(seg.start_angle);
                    w.WriteBD(seg.end_angle);
                    w.WriteB(seg.is_ccw);
                    break;
                case 4:
                    WriteSplineBits(w, has_fitpoints, *seg.spline);
                    break;
                default:
                    break;
            }
        }
        w.WriteBL(static_cast<std::uint32_t>(p.boundary_handle_count));
    } else {
        w.WriteB(p.bulges_present);
        w.WriteB(p.closed);
        w.WriteBL(static_cast<std::uint32_t>(p.polyline_points.size()));
        for (std::size_t k = 0; k < p.polyline_points.size(); ++k) {
            w.WriteRD(p.polyline_points[k].x);
            w.WriteRD(p.polyline_points[k].y);
            if (p.bulges_present) w.WriteBD(p.bulges[k]);
        }
        w.WriteBL(static_cast<std::uint32_t>(p.boundary_handle_count));
    }
}

}

bool TryParseHatchGeometry(io::BitReader& br, io::BitReader* strings, DwgVersion version,
                           std::int64_t window_end_bit, std::int64_t region_end_bit,
                           HatchGeometryBits* out) {
    if (out == nullptr) return false;
    try {
        const bool has_gradient = IsR2004Plus(version);
        const bool has_fitpoints = IsR2010Plus(version);
        const bool strings_inline = StringsInline(version);
        const bool tu_inline = !strings_inline && strings == nullptr;
        out->source_strings_in_stream = !strings_inline;

        if (tu_inline) br.SetStringMode(io::StringMode::kTu);
        bool ok = true;

        if (has_gradient) {
            out->is_gradient_fill = br.ReadBL();
            out->gradient_reserved = br.ReadBL();
            out->gradient_angle = br.ReadBD();
            out->gradient_shift = br.ReadBD();
            out->gradient_single_color = br.ReadBL();
            out->gradient_tint = br.ReadBD();
            const auto num_colors = br.ReadBL();
            if (num_colors < 0 || num_colors > 1000) return false;
            out->gradient_colors.resize(static_cast<std::size_t>(num_colors));
            for (auto& c : out->gradient_colors) {
                c.shift_value = br.ReadBD();
                c.cmc = ReadCmc(br, strings, strings_inline, tu_inline, &ok);
                if (!ok) return false;
            }
            if (strings_inline) {
                ReadInlineString(br, &out->gradient_name);
            } else if (strings != nullptr) {
                if (!ReadTuString(*strings, &out->gradient_name)) return false;
            } else {
                out->gradient_name.value = br.ReadTV();
                out->gradient_name.trailing_nul = br.LastTvTrailingNul();
            }
        }

        out->elevation = br.ReadBD();
        double ex = 0.0, ey = 0.0, ez = 1.0;
        br.Read3BD(ex, ey, ez);
        out->extrusion = Vec3{ex, ey, ez};
        if (strings_inline) {
            ReadInlineString(br, &out->pattern_name);
        } else if (strings != nullptr) {
            if (!ReadTuString(*strings, &out->pattern_name)) return false;
        } else {
            out->pattern_name.value = br.ReadTV();
            out->pattern_name.trailing_nul = br.LastTvTrailingNul();
        }
        out->solid_fill = br.ReadB();
        out->is_associative = br.ReadB();

        const auto num_paths = br.ReadBL();
        if (num_paths < 0 || num_paths > 1000) return false;
        bool has_derived = false;
        out->paths.resize(static_cast<std::size_t>(num_paths));
        for (auto& p : out->paths) {
            if (!ReadPathBits(br, has_fitpoints, &p)) return false;
            has_derived |= (p.flag & 0x4) != 0;
        }

        out->style = br.ReadBS();
        out->pattern_type = br.ReadBS();
        if (!out->solid_fill) {
            out->pattern_angle = br.ReadBD();
            out->pattern_scale = br.ReadBD();
            out->pattern_double = br.ReadB();
            const auto num_def_lines = br.ReadBS();
            if (num_def_lines < 0 || num_def_lines > 1000) return false;
            out->pattern_lines.resize(static_cast<std::size_t>(num_def_lines));
            for (auto& line : out->pattern_lines) {
                line.angle = br.ReadBD();
                double bx = 0.0, by = 0.0, ox = 0.0, oy = 0.0;
                bx = br.ReadBD();
                by = br.ReadBD();
                ox = br.ReadBD();
                oy = br.ReadBD();
                line.base_point = Vec2{bx, by};
                line.offset = Vec2{ox, oy};
                const auto num_dashes = br.ReadBS();
                if (num_dashes < 0 || num_dashes > 1000) return false;
                line.dashes.resize(static_cast<std::size_t>(num_dashes));
                for (auto& d : line.dashes) d = br.ReadBD();
            }
        }
        if (has_derived) out->pixel_size = br.ReadBD();

        const auto num_seeds = br.ReadBL();
        if (num_seeds < 0 || num_seeds > 10000) return false;
        out->seed_points.resize(static_cast<std::size_t>(num_seeds));
        for (auto& s : out->seed_points) {
            double x = 0.0, y = 0.0;
            br.Read2RD(x, y);
            s = Vec2{x, y};
        }

        const std::int64_t pos = br.BitPosition();
        if (pos > window_end_bit) return false;
        out->tail_bit_len = window_end_bit - pos;
        out->tail_bytes.assign(static_cast<std::size_t>((out->tail_bit_len + 7) / 8), 0);
        for (std::int64_t i = 0; i < out->tail_bit_len; ++i) {
            if (br.ReadB()) {
                out->tail_bytes[static_cast<std::size_t>(i >> 3)] |=
                    static_cast<std::uint8_t>(0x80u >> (i & 7));
            }
        }

        if (region_end_bit > window_end_bit && br.BitPosition() == window_end_bit) {
            out->had_string_region = true;
            out->region_bit_len = region_end_bit - window_end_bit;
            out->region_bytes.assign(static_cast<std::size_t>((out->region_bit_len + 7) / 8), 0);
            for (std::int64_t i = 0; i < out->region_bit_len; ++i) {
                if (br.ReadB()) {
                    out->region_bytes[static_cast<std::size_t>(i >> 3)] |=
                        static_cast<std::uint8_t>(0x80u >> (i & 7));
                }
            }
        }
    } catch (const io::BitStreamError&) {
        return false;
    }
    return true;
}

void WriteHatchGeometry(io::BitWriter& w, DwgVersion version, const HatchGeometryBits& g,
                        Diagnostics* diags) {
    const bool has_gradient = IsR2004Plus(version);
    const bool has_fitpoints = IsR2010Plus(version);
    const bool strings_inline = StringsInline(version);

    const bool collect = !strings_inline;
    std::vector<std::string> central;

    if (has_gradient) {
        w.WriteBL(static_cast<std::uint32_t>(g.is_gradient_fill));
        w.WriteBL(static_cast<std::uint32_t>(g.gradient_reserved));
        w.WriteBD(g.gradient_angle);
        w.WriteBD(g.gradient_shift);
        w.WriteBL(static_cast<std::uint32_t>(g.gradient_single_color));
        w.WriteBD(g.gradient_tint);
        w.WriteBL(static_cast<std::uint32_t>(g.gradient_colors.size()));
        for (const auto& c : g.gradient_colors) {
            w.WriteBD(c.shift_value);
            WriteCmc(w, strings_inline, g.source_strings_in_stream, c.cmc,
                     collect ? &central : nullptr, diags);
        }
        WriteString(w, strings_inline, g.source_strings_in_stream, g.gradient_name,
                    collect ? &central : nullptr, diags);
    }

    w.WriteBD(g.elevation);
    w.Write3BD(g.extrusion.x, g.extrusion.y, g.extrusion.z);
    WriteString(w, strings_inline, g.source_strings_in_stream, g.pattern_name,
                collect ? &central : nullptr, diags);
    w.WriteB(g.solid_fill);
    w.WriteB(g.is_associative);

    w.WriteBL(static_cast<std::uint32_t>(g.paths.size()));
    for (const auto& p : g.paths) WritePathBits(w, has_fitpoints, p);

    w.WriteBS(g.style);
    w.WriteBS(g.pattern_type);
    if (!g.solid_fill) {
        w.WriteBD(g.pattern_angle);
        w.WriteBD(g.pattern_scale);
        w.WriteB(g.pattern_double);
        w.WriteBS(static_cast<std::int16_t>(g.pattern_lines.size()));
        for (const auto& line : g.pattern_lines) {
            w.WriteBD(line.angle);
            w.WriteBD(line.base_point.x);
            w.WriteBD(line.base_point.y);
            w.WriteBD(line.offset.x);
            w.WriteBD(line.offset.y);
            w.WriteBS(static_cast<std::int16_t>(line.dashes.size()));
            for (const auto d : line.dashes) w.WriteBD(d);
        }
    }
    bool has_derived = false;
    for (const auto& p : g.paths) has_derived |= (p.flag & 0x4) != 0;
    if (has_derived) w.WriteBD(g.pixel_size);

    w.WriteBL(static_cast<std::uint32_t>(g.seed_points.size()));
    for (const auto& s : g.seed_points) {
        w.WriteRD(s.x);
        w.WriteRD(s.y);
    }

    if (strings_inline) {
        if (!g.source_strings_in_stream) {
            for (std::int64_t i = 0; i < g.tail_bit_len; ++i) {
                w.WriteB(((g.tail_bytes[static_cast<std::size_t>(i >> 3)] >>
                           (7 - (i & 7))) & 1) != 0);
            }
        }
        return;
    }
    for (std::int64_t i = 0; i < g.tail_bit_len; ++i) {
        w.WriteB(((g.tail_bytes[static_cast<std::size_t>(i >> 3)] >>
                   (7 - (i & 7))) & 1) != 0);
    }
    if (g.had_string_region) {
        for (std::int64_t i = 0; i < g.region_bit_len; ++i) {
            w.WriteB(((g.region_bytes[static_cast<std::size_t>(i >> 3)] >>
                       (7 - (i & 7))) & 1) != 0);
        }
        w.WriteB(true);
    } else {

        EmitStringRegion(w, central);
    }
}

}
