#include "dwg/core/model/entities/hatch.hpp"

#include <cmath>
#include <iomanip>
#include <sstream>

#include "dwg/core/model/entities/hatch_geometry.hpp"
#include "dwg/core/model/geometry.hpp"

namespace dwg::core {
namespace {

int ArcSampleCount(double a1, double a2) {
    const double span = std::fabs(a2 - a1) / 0.2;
    auto n = static_cast<int>(span);
    if (n < 4) n = 4;
    if (n > 4096) n = 4096;
    return n;
}

void AddArcPoints(std::vector<Vec2>& out, const Vec2& c, double r, double a1, double a2) {
    const int n = ArcSampleCount(a1, a2);
    for (int k = 0; k <= n; ++k) {
        const double a = a1 + (a2 - a1) * k / n;
        out.push_back(Vec2{c.x + r * std::cos(a), c.y + r * std::sin(a)});
    }
}

void AddEllipseArcPoints(std::vector<Vec2>& out, const Vec2& c, const Vec2& major,
                         double ratio, double a1, double a2) {
    const double theta = std::atan2(major.y, major.x);
    const double a = std::sqrt(major.x * major.x + major.y * major.y);
    const double b = a * ratio;
    const double cos_t = std::cos(theta), sin_t = std::sin(theta);
    const int n = ArcSampleCount(a1, a2);
    for (int k = 0; k <= n; ++k) {
        const double t = a1 + (a2 - a1) * k / n;
        const double ct = std::cos(t), st = std::sin(t);
        out.push_back(Vec2{c.x + a * ct * cos_t - b * st * sin_t,
                           c.y + a * ct * sin_t + b * st * cos_t});
    }
}

bool PointInRing(const std::vector<Vec2>& ring, Vec2 p) {
    bool inside = false;
    for (std::size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++) {
        const Vec2& a = ring[i];
        const Vec2& b = ring[j];
        if ((a.y > p.y) != (b.y > p.y) &&
            p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x)
            inside = !inside;
    }
    return inside;
}

}

std::vector<Vec2> Hatch::BoundaryPoints() const {
    std::vector<Vec2> pts;
    for (const auto& path : paths_) {
        for (const auto& seg : path.segments) {
            switch (seg.curve_type) {
                case 1:
                    pts.push_back(seg.p1);
                    pts.push_back(seg.p2);
                    break;
                case 2:
                    AddArcPoints(pts, seg.center, seg.radius, seg.start_angle, seg.end_angle);
                    break;
                case 3:
                    AddEllipseArcPoints(pts, seg.center, seg.major_axis, seg.ratio,
                                        seg.start_angle, seg.end_angle);
                    break;
                case 4:

                    for (const auto& cp : seg.control_points) pts.push_back(cp);
                    break;
                default:
                    for (const auto& p : seg.polyline_points) pts.push_back(p);
                    if (seg.closed && !seg.polyline_points.empty())
                        pts.push_back(seg.polyline_points.front());
                    break;
            }
        }
    }
    return pts;
}

Box3 Hatch::Bounds() const {

    Box3 box;
    for (const auto& p : BoundaryPoints()) box.Add(p);
    return box;
}

bool Hatch::HitTest(const Vec3& point, double tolerance) const {

    if (std::abs(point.z - elevation_) > tolerance) return false;

    const auto rings = HatchBoundaryRings(*this);
    if (!rings.empty()) {
        for (const auto& ring : rings) {
            for (std::size_t i = 0; i < ring.size(); ++i) {
                const Vec2& a = ring[i];
                const Vec2& b = ring[(i + 1) % ring.size()];
                if (DistancePointToSegment(point.Xy(), a, b) <= tolerance) return true;
            }
        }
        const Vec2 p = point.Xy();
        for (const auto& group : HatchFillGroups(rings, style_)) {
            int parity = 0;
            for (const std::size_t idx : group) {
                if (PointInRing(rings[idx], p)) ++parity;
            }
            if ((parity & 1) == 1) return true;
        }
        return false;
    }

    const auto pts = BoundaryPoints();
    const double t2 = tolerance * tolerance;
    for (const auto& q : pts) {
        const double dx = point.x - q.x;
        const double dy = point.y - q.y;
        if (dx * dx + dy * dy <= t2) return true;
    }
    return false;
}

std::vector<Grip> Hatch::Grips() const {

    if (solid_fill_) {
        if (!seed_points_.empty()) {
            return {Grip{0, Vec3{seed_points_.front().x, seed_points_.front().y, elevation_},
                         "origin"}};
        }
        const Box3 box = Bounds();
        if (box.IsValid()) {
            return {Grip{0,
                         Vec3{0.5 * (box.MinX() + box.MaxX()), 0.5 * (box.MinY() + box.MaxY()),
                              elevation_},
                         "origin"}};
        }
    }

    const auto pts = BoundaryPoints();
    if (pts.empty()) return {};
    return {Grip{0, Vec3{pts.front().x, pts.front().y, elevation_}, "origin"}};
}

EditStatus Hatch::MoveGrip(std::uint32_t index, const Vec3& to) {
    if (index != 0 || Grips().empty())
        return EditStatus::Fail("Hatch 只有 0 号把子（origin）");

    const double dx = to.x - Grips()[0].position.x;
    const double dy = to.y - Grips()[0].position.y;
    for (auto& path : paths_) {
        for (auto& seg : path.segments) {
            if (seg.is_polyline) {
                for (auto& p : seg.polyline_points) {
                    p.x += dx;
                    p.y += dy;
                }
            }
            seg.p1.x += dx; seg.p1.y += dy;
            seg.p2.x += dx; seg.p2.y += dy;
            seg.center.x += dx; seg.center.y += dy;

            for (auto& cp : seg.control_points) {
                cp.x += dx;
                cp.y += dy;
            }
        }
    }
    for (auto& s : seed_points_) {
        s.x += dx;
        s.y += dy;
    }
    MarkModelEdited();
    return EditStatus::Success();
}

EditStatus Hatch::Translate(const Vec3& delta) {
    for (auto& path : paths_) {
        for (auto& seg : path.segments) {
            if (seg.is_polyline) {
                for (auto& p : seg.polyline_points) {
                    p.x += delta.x;
                    p.y += delta.y;
                }
            }
            seg.p1.x += delta.x; seg.p1.y += delta.y;
            seg.p2.x += delta.x; seg.p2.y += delta.y;
            seg.center.x += delta.x; seg.center.y += delta.y;

            for (auto& cp : seg.control_points) {
                cp.x += delta.x;
                cp.y += delta.y;
            }
        }
    }
    for (auto& s : seed_points_) {
        s.x += delta.x;
        s.y += delta.y;
    }
    elevation_ += delta.z;
    MarkModelEdited();
    return EditStatus::Success();
}

std::string Hatch::Describe() const {
    std::ostringstream os;
    os << "Hatch h=0x" << std::hex << std::uppercase << HandleId() << std::dec << " paths="
       << paths_.size() << " pattern=\"" << pattern_name_ << "\""
       << (solid_fill_ ? " [solid]" : "");
    return os.str();
}

std::vector<edit::PropertyRow> Hatch::CustomProperties() const {
    const Vec2 origin = pattern_lines_.empty() ? Vec2{} : pattern_lines_.front().base_point;
    return {edit::TextRow("填充", "patternName", pattern_name_, false),
            edit::BoolRow("填充", "solidFill", solid_fill_ ? "1" : "0"),
            edit::BoolRow("填充", "associative", is_associative_ ? "1" : "0"),
            edit::EnumRowWith("填充", "style", std::to_string(style_),
                              {edit::Choice(0, "普通"), edit::Choice(1, "外部"),
                               edit::Choice(2, "忽略")}),
            edit::EnumRowWith("填充", "patternType", std::to_string(pattern_type_),
                              {edit::Choice(0, "用户定义"), edit::Choice(1, "预定义"),
                               edit::Choice(2, "自定义")}),
            edit::AngleRow("填充", "patternAngle", pattern_angle_),
            edit::NumberRow("填充", "patternScale", edit::FormatNumber(pattern_scale_)),
            edit::NumberRow("填充", "patternOriginX", edit::FormatNumber(origin.x)),
            edit::NumberRow("填充", "patternOriginY", edit::FormatNumber(origin.y)),
            edit::BoolRow("填充", "patternDouble", pattern_double_ ? "1" : "0"),
            edit::NumberRow("填充", "elevation", edit::FormatNumber(elevation_)),
            edit::NumberRow("填充", "pathCount", std::to_string(paths_.size()), true)};
}

EditStatus Hatch::Apply(const edit::EditCommand& command) {

    if (command.kind == edit::EditCommandKind::kSetScalar &&
        IsCommonScalarKey(command.key))
        return Entity::Apply(command);

    using K = edit::EditCommandKind;
    if (command.kind == K::kSetText) {
        if (command.key != "patternName")
            return EditStatus::Fail("HATCH 不认识文本键: " + command.key);
        SetPatternName(command.text);
        return EditStatus::Success();
    }
    if (command.kind != K::kSetScalar) return Entity::Apply(command);
    if (command.key == "solidFill") { SetSolidFill(command.scalar != 0.0); return EditStatus::Success(); }
    if (command.key == "associative") { SetIsAssociative(command.scalar != 0.0); return EditStatus::Success(); }
    if (command.key == "patternDouble") { SetPatternDouble(command.scalar != 0.0); return EditStatus::Success(); }
    if (command.key == "style") {
        if (command.scalar < 0.0 || command.scalar > 2.0)
            return EditStatus::Fail("填充样式必须在 0..2");
        SetStyle(static_cast<std::int16_t>(command.scalar));
        return EditStatus::Success();
    }
    if (command.key == "patternType") {
        if (command.scalar < 0.0 || command.scalar > 2.0)
            return EditStatus::Fail("图案类型必须在 0..2");
        SetPatternType(static_cast<std::int16_t>(command.scalar));
        return EditStatus::Success();
    }
    if (command.key == "patternAngle") { SetPatternAngle(command.scalar); return EditStatus::Success(); }
    if (command.key == "patternScale") {
        if (!(command.scalar > 0.0)) return EditStatus::Fail("图案缩放必须为正");
        SetPatternScale(command.scalar);
        return EditStatus::Success();
    }
    if (command.key == "patternOriginX" || command.key == "patternOriginY") {
        if (pattern_lines_.empty())
            return EditStatus::Fail("HATCH 没有图案线，无法设置原点");
        if (!std::isfinite(command.scalar))
            return EditStatus::Fail("图案原点必须为有限数值");
        const double old_x = pattern_lines_.front().base_point.x;
        const double old_y = pattern_lines_.front().base_point.y;
        const double new_x = command.key == "patternOriginX" ? command.scalar : old_x;
        const double new_y = command.key == "patternOriginY" ? command.scalar : old_y;
        const double dx = new_x - old_x;
        const double dy = new_y - old_y;
        for (auto& line : pattern_lines_) {
            line.base_point.x += dx;
            line.base_point.y += dy;
        }
        MarkModelEdited();
        return EditStatus::Success();
    }
    if (command.key == "elevation") { SetElevation(command.scalar); return EditStatus::Success(); }
    return EditStatus::Fail("HATCH 不认识数值键: " + command.key);
}

EditStatus Hatch::Transform(const Matrix2d& m) {

    const double rot = m.RotationAngle();
    const bool mirrored = m.IsMirrored();
    for (auto& path : paths_) {
        for (auto& seg : path.segments) {
            seg.p1 = m.Apply(seg.p1);
            seg.p2 = m.Apply(seg.p2);
            seg.center = m.Apply(seg.center);
            const Vec2 major{seg.major_axis.x, seg.major_axis.y};
            const Vec2 rotated = m.ApplyVector(major);
            seg.major_axis = Vec2{rotated.x, rotated.y};
            if (seg.radius > 0.0) seg.radius *= m.AverageScale();
            if (seg.curve_type == 2) {

                if (mirrored) {
                    const double s = seg.start_angle;
                    const double e = seg.end_angle;
                    seg.start_angle = -e + rot;
                    seg.end_angle = -s + rot;
                } else {
                    seg.start_angle += rot;
                    seg.end_angle += rot;
                }
            }
            for (auto& p : seg.control_points) p = m.Apply(p);
            for (auto& p : seg.polyline_points) p = m.Apply(p);
            if (mirrored) {

                for (double& b : seg.bulges) b = -b;
            }
        }
    }
    for (auto& p : seed_points_) p = m.Apply(p);

    if (mirrored) {
        SetPatternAngle(-pattern_angle_ + rot);
    } else {
        SetPatternAngle(pattern_angle_ + rot);
    }
    const double scale = m.AverageScale();
    if (scale > 0.0 && pattern_scale_ > 0.0) SetPatternScale(pattern_scale_ * scale);
    SetExtrusion(m.ApplyVector(extrusion_));
    return EditStatus::Success();
}

}
