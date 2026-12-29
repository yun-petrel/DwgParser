#include "dwg/core/objects/reader/entity_reader.hpp"

#include <cmath>

#include "entity_reader_families.hpp"
#include "dwg/core/model/entities/hatch.hpp"

namespace dwg::core::objects::families {
namespace {

HatchGradientStop ReadGradientCmc(io::BitReader& br) {
    HatchGradientStop stop;
    stop.aci_index = static_cast<std::int32_t>(br.ReadBS());
    stop.rgb = static_cast<std::uint32_t>(br.ReadBL()) & 0xFFFFFFu;
    const std::uint8_t flag = static_cast<std::uint8_t>(br.ReadRC());
    if (flag < 4) {
        if ((flag & 1) != 0) (void)br.ReadTV();
        if ((flag & 2) != 0) (void)br.ReadTV();
    }
    return stop;
}

void ReadSplineSegment(io::BitReader& br, HatchSegment& seg, bool has_fitpoints) {
    seg.curve_type = 4;
    seg.degree = static_cast<int>(br.ReadBL());
    seg.rational = br.ReadB();
    const bool periodic = br.ReadB();
    (void)periodic;
    const auto num_knots = static_cast<std::int32_t>(br.ReadBL());
    const auto num_ctrl = static_cast<std::int32_t>(br.ReadBL());
    if (num_knots < 0 || num_knots > 100000 || num_ctrl < 0 || num_ctrl > 100000)
        throw io::BitStreamError("HATCH 样条段计数越界");
    seg.knots.resize(static_cast<std::size_t>(num_knots));
    for (auto& k : seg.knots) k = br.ReadBD();
    seg.control_points.resize(static_cast<std::size_t>(num_ctrl));
    seg.weights.assign(static_cast<std::size_t>(num_ctrl), 0.0);
    for (std::int32_t k = 0; k < num_ctrl; ++k) {
        double x = 0.0, y = 0.0;
        br.Read2RD(x, y);
        seg.control_points[static_cast<std::size_t>(k)] = Vec2{x, y};
        if (seg.rational) seg.weights[static_cast<std::size_t>(k)] = br.ReadBD();
    }
    if (has_fitpoints) {

        const auto num_fit = static_cast<std::int32_t>(br.ReadBL());
        if (num_fit < 0 || num_fit > 100000) throw io::BitStreamError("HATCH 拟合点计数越界");
        for (std::int32_t k = 0; k < num_fit; ++k) {
            double fx = 0.0, fy = 0.0;
            br.Read2RD(fx, fy);
        }
        if (num_fit > 0) {
            double sx = 0.0, sy = 0.0, ex = 0.0, ey = 0.0;
            br.Read2RD(sx, sy);
            br.Read2RD(ex, ey);
        }
    }
}

bool ReadPath(io::BitReader& br, HatchPath& path, bool has_fitpoints) {
    path.flag = static_cast<std::uint32_t>(br.ReadBL());
    if ((path.flag & 2) == 0) {

        const auto num_segs = static_cast<std::int32_t>(br.ReadBL());
        if (num_segs < 0 || num_segs > 100000) throw io::BitStreamError("HATCH 段计数越界");
        path.segments.resize(static_cast<std::size_t>(num_segs));
        for (std::int32_t s = 0; s < num_segs; ++s) {
            HatchSegment& seg = path.segments[static_cast<std::size_t>(s)];
            const auto curve_type = static_cast<std::uint8_t>(br.ReadRC());
            seg.curve_type = curve_type;
            switch (curve_type) {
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
                    (void)br.ReadB();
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
                    (void)br.ReadB();
                    break;
                }
                case 4:
                    ReadSplineSegment(br, seg, has_fitpoints);
                    break;
                default:
                    throw io::BitStreamError("HATCH 边界段类型未知（curve_type=" +
                                             std::to_string(curve_type) + "）");
            }
        }

        const auto boundary = static_cast<std::int32_t>(br.ReadBL());
        if (boundary < 0 || boundary > 10000) throw io::BitStreamError("HATCH 边界句柄计数越界");
        path.boundary_handle_count = static_cast<std::uint32_t>(boundary);
    } else {

        HatchSegment seg;
        seg.curve_type = 0;
        seg.is_polyline = true;
        const bool bulges_present = br.ReadB();
        seg.closed = br.ReadB();
        const auto num_pts = static_cast<std::int32_t>(br.ReadBL());
        if (num_pts < 0 || num_pts > 100000) throw io::BitStreamError("HATCH 折线点计数越界");
        seg.polyline_points.resize(static_cast<std::size_t>(num_pts));
        if (bulges_present) seg.bulges.resize(static_cast<std::size_t>(num_pts), 0.0);
        for (std::int32_t k = 0; k < num_pts; ++k) {
            double x = 0.0, y = 0.0;
            br.Read2RD(x, y);
            seg.polyline_points[static_cast<std::size_t>(k)] = Vec2{x, y};
            if (bulges_present) seg.bulges[static_cast<std::size_t>(k)] = br.ReadBD();
        }
        const auto boundary = static_cast<std::int32_t>(br.ReadBL());
        if (boundary < 0 || boundary > 10000) throw io::BitStreamError("HATCH 边界句柄计数越界");
        path.boundary_handle_count = static_cast<std::uint32_t>(boundary);
        path.segments.push_back(std::move(seg));
    }
    return true;
}

}

std::unique_ptr<Entity> ReadHatch(io::BitReader& br, DwgVersion version, std::uint64_t handle) {
    auto hatch = std::make_unique<Hatch>(handle);
    const bool has_gradient = IsR2004Plus(version);
    const bool has_fitpoints = IsR2010Plus(version);
    hatch->SetHasGradientBlock(has_gradient);
    hatch->SetHasSplineFitpoints(has_fitpoints);

    if (has_gradient) {
        hatch->SetIsGradientFill(br.ReadBL() != 0);
        (void)br.ReadBL();
        hatch->SetGradientAngle(br.ReadBD());
        hatch->SetGradientShift(br.ReadBD());
        hatch->SetGradientSingleColor(br.ReadBL() != 0);
        hatch->SetGradientTint(br.ReadBD());
        const auto num_colors = static_cast<std::int32_t>(br.ReadBL());
        if (num_colors < 0 || num_colors > 1000) throw io::BitStreamError("HATCH 渐变色计数越界");
        for (std::int32_t i = 0; i < num_colors; ++i) {
            const double shift = br.ReadBD();
            HatchGradientStop stop = ReadGradientCmc(br);
            stop.shift = shift;
            hatch->MutableGradientColors().push_back(stop);
        }
        hatch->SetGradientName(br.ReadTV());
    }

    hatch->SetElevation(br.ReadBD());
    double ex = 0.0, ey = 0.0, ez = 1.0;
    br.Read3BD(ex, ey, ez);
    hatch->SetExtrusion(Vec3{ex, ey, ez});
    hatch->SetPatternName(br.ReadTV());
    const bool solid_fill = br.ReadB();
    hatch->SetSolidFill(solid_fill);
    hatch->SetIsAssociative(br.ReadB());

    const auto num_paths = static_cast<std::int32_t>(br.ReadBL());
    if (num_paths < 0 || num_paths > 1000) throw io::BitStreamError("HATCH 路径计数越界");
    bool has_derived = false;
    for (std::int32_t p = 0; p < num_paths; ++p) {
        HatchPath path;
        ReadPath(br, path, has_fitpoints);
        has_derived |= (path.flag & 0x4) != 0;
        hatch->MutablePaths().push_back(std::move(path));
    }

    hatch->SetStyle(br.ReadBS());
    hatch->SetPatternType(br.ReadBS());
    if (!solid_fill) {
        hatch->SetPatternAngle(br.ReadBD());
        hatch->SetPatternScale(br.ReadBD());
        hatch->SetPatternDouble(br.ReadB());
        const auto num_def_lines = static_cast<std::int32_t>(br.ReadBS());
        if (num_def_lines < 0 || num_def_lines > 1000)
            throw io::BitStreamError("HATCH 图案线计数越界");
        for (std::int32_t i = 0; i < num_def_lines; ++i) {
            HatchPatternLine line;
            line.angle = br.ReadBD();
            double bx = 0.0, by = 0.0, ox = 0.0, oy = 0.0;
            bx = br.ReadBD();
            by = br.ReadBD();
            ox = br.ReadBD();
            oy = br.ReadBD();
            line.base_point = Vec2{bx, by};
            line.offset = Vec2{ox, oy};
            const auto num_dashes = static_cast<std::int32_t>(br.ReadBS());
            if (num_dashes < 0 || num_dashes > 1000)
                throw io::BitStreamError("HATCH 破折计数越界");
            line.dashes.resize(static_cast<std::size_t>(num_dashes));
            for (auto& d : line.dashes) d = br.ReadBD();
            hatch->MutablePatternLines().push_back(std::move(line));
        }
    }
    if (has_derived) hatch->SetPixelSize(br.ReadBD());

    const auto num_seeds = static_cast<std::int32_t>(br.ReadBL());
    if (num_seeds < 0 || num_seeds > 10000) throw io::BitStreamError("HATCH 种子点计数越界");
    for (std::int32_t i = 0; i < num_seeds; ++i) {
        double sx = 0.0, sy = 0.0;
        br.Read2RD(sx, sy);
        hatch->MutableSeedPoints().push_back(Vec2{sx, sy});
    }
    return hatch;
}

}
