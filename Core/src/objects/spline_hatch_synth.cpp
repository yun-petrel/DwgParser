#include "dwg/core/objects/spline_hatch_synth.hpp"

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "dwg/core/compat/gbk.hpp"
#include "dwg/core/objects/hatch_geometry_codec.hpp"
#include "dwg/core/objects/spline_geometry_codec.hpp"

namespace dwg::core::objects {
namespace {

using io::BitWriter;

std::size_t DecodeUtf8Cp(const std::string& s, std::size_t i, std::uint32_t* cp) {
    const auto b0 = static_cast<std::uint8_t>(s[i]);
    if (b0 < 0x80) { *cp = b0; return 1; }
    const std::size_t n = s.size();
    if ((b0 & 0xE0) == 0xC0 && i + 1 < n) {
        *cp = (static_cast<std::uint32_t>(b0 & 0x1F) << 6) |
              (static_cast<std::uint8_t>(s[i + 1]) & 0x3F);
        return 2;
    }
    if ((b0 & 0xF0) == 0xE0 && i + 2 < n) {
        *cp = (static_cast<std::uint32_t>(b0 & 0x0F) << 12) |
              (static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[i + 1]) & 0x3F) << 6) |
              (static_cast<std::uint8_t>(s[i + 2]) & 0x3F);
        return 3;
    }
    if ((b0 & 0xF8) == 0xF0 && i + 3 < n) {
        *cp = (static_cast<std::uint32_t>(b0 & 0x07) << 18) |
              (static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[i + 1]) & 0x3F) << 12) |
              (static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[i + 2]) & 0x3F) << 6) |
              (static_cast<std::uint8_t>(s[i + 3]) & 0x3F);
        return 4;
    }
    *cp = 0xFFFD;
    return 1;
}

std::vector<std::uint8_t> EncodeTvBytes(const std::string& value) {
    bool ascii = true;
    for (const char c : value) {
        if (static_cast<std::uint8_t>(c) > 0x7F) { ascii = false; break; }
    }
    if (ascii) return std::vector<std::uint8_t>(value.begin(), value.end());
    std::vector<std::uint8_t> gbk;
    bool ok = true;
    std::size_t i = 0;
    while (i < value.size()) {
        std::uint32_t cp = 0;
        i += DecodeUtf8Cp(value, i, &cp);
        if (cp < 0x80) {
            gbk.push_back(static_cast<std::uint8_t>(cp));
            continue;
        }
        const std::uint16_t code = compat::UnicodeToGbk(cp);
        if (code == 0) { ok = false; break; }
        gbk.push_back(static_cast<std::uint8_t>(code >> 8));
        gbk.push_back(static_cast<std::uint8_t>(code & 0xFF));
    }
    if (ok) {
        std::string back;
        if (compat::TryDecodeGbk(gbk, back) && back == value) return gbk;
    }
    return std::vector<std::uint8_t>(value.begin(), value.end());
}

HatchRawTv InlineTv(const std::string& value, bool trailing_nul) {
    HatchRawTv tv;
    tv.bytes = EncodeTvBytes(value);
    if (trailing_nul) tv.bytes.push_back(0);
    tv.len = static_cast<std::int16_t>(tv.bytes.size());
    return tv;
}

}

void WriteSyntheticSplineBody(io::BitWriter& w, DwgVersion version, const EditOp& op) {
    SplineGeometry g;
    g.scenario = 1;
    g.flags1 = 0;
    g.knot_param = 0;
    g.degree = op.spline_degree;
    g.nurbs_branch = true;
    g.rational = !op.weights.empty();
    g.closed = op.closed;
    g.periodic = false;
    g.knot_tolerance = op.knot_tol;
    g.control_tolerance = op.ctrl_tol;
    g.knots = op.knots;
    const std::size_t n = op.poly_xs.size();
    g.control_points.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        const double z = i < op.ctrl_z.size() ? op.ctrl_z[i] : 0.0;
        g.control_points.push_back(Vec3{op.poly_xs[i], op.poly_ys[i], z});
    }
    g.weights = op.weights;
    WriteSplineGeometry(w, version, g);
}

void WriteSyntheticHatchBody(io::BitWriter& w, DwgVersion version, const EditOp& op) {
    const bool solid = op.kind == EditOp::Kind::kAddHatchSolid;
    const bool multi_ring = op.kind == EditOp::Kind::kAddHatchPatternRings;
    HatchGeometryBits g;

    g.is_gradient_fill = 0;
    g.gradient_reserved = 0;
    g.gradient_angle = 0.0;
    g.gradient_shift = 0.0;
    g.gradient_single_color = 0;
    g.gradient_tint = 0.0;

    g.elevation = op.elevation;
    g.extrusion = Vec3{0.0, 0.0, 1.0};
    g.solid_fill = solid;
    g.is_associative = false;

    const auto make_path = [](const std::vector<double>& xs,
                              const std::vector<double>& ys, bool closed,
                              const std::vector<double>& bulges) {
        HatchPathBits p;
        p.flag = 7;
        p.is_polyline_path = true;
        p.bulges_present = !bulges.empty();
        p.closed = closed;
        p.polyline_points.reserve(xs.size());
        for (std::size_t i = 0; i < xs.size(); ++i) {
            p.polyline_points.push_back(Vec2{xs[i], ys[i]});
        }
        p.bulges = bulges;
        p.boundary_handle_count = 0;
        return p;
    };
    if (multi_ring) {
        for (const auto& r : op.rings) {
            g.paths.push_back(make_path(r.xs, r.ys, r.closed, r.bulges));
        }
    } else {
        g.paths.push_back(make_path(op.poly_xs, op.poly_ys, op.closed, op.bulges));
    }

    g.style = 0;
    g.pattern_type = 1;
    if (!solid) {
        g.pattern_angle = op.pattern_angle;
        g.pattern_scale = op.pattern_scale;
        g.pattern_double = false;
        g.pattern_lines.reserve(op.pattern_lines.size());
        for (const auto& ln : op.pattern_lines) {
            HatchPatternLineBits out;
            out.angle = ln.angle;
            out.base_point = Vec2{ln.base_x, ln.base_y};
            out.offset = Vec2{ln.off_x, ln.off_y};
            out.dashes = ln.dashes;
            g.pattern_lines.push_back(std::move(out));
        }
    }
    g.pixel_size = op.pixel_size;

    double sx = 0.0, sy = 0.0;
    if (op.has_seed) {
        sx = op.seed_x;
        sy = op.seed_y;
    } else {
        const std::vector<double>* fx = multi_ring
            ? (op.rings.empty() ? nullptr : &op.rings[0].xs)
            : &op.poly_xs;
        const std::vector<double>* fy = multi_ring
            ? (op.rings.empty() ? nullptr : &op.rings[0].ys)
            : &op.poly_ys;
        if (fx != nullptr && !fx->empty()) {
            sx = (*fx)[0];
            sy = (*fy)[0];
        }
    }
    g.seed_points.push_back(Vec2{sx, sy});

    const std::string name = solid ? std::string("SOLID") : op.pattern_name;
    if (IsR2007Plus(version)) {

        g.gradient_name.value.clear();
        g.pattern_name.value = name;
    } else if (version == DwgVersion::kAc1015) {
        g.pattern_name.raw = InlineTv(name, true);
    } else {
        g.pattern_name.raw = InlineTv(name, false);
    }
    WriteHatchGeometry(w, version, g);
}

}
