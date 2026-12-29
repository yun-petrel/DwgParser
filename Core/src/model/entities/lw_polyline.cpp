#include "dwg/core/model/entities/lw_polyline.hpp"

#include <cmath>
#include <iomanip>
#include <sstream>

#include "dwg/core/model/entities/hatch_geometry.hpp"
#include "dwg/core/model/geometry.hpp"

namespace dwg::core {
namespace {

constexpr double kTwoPi = 6.283185307179586476925286766559;
constexpr double kHalfPi = 1.5707963267948966192313216916398;

struct BulgeArc {
    Vec2 center{};
    double radius = 0.0;
    double start = 0.0;
    double sweep = 0.0;
};

bool MakeBulgeArc(Vec2 p1, Vec2 p2, double bulge, BulgeArc* arc) {
    if (std::fabs(bulge) < 1e-12) return false;
    const double dx = p2.x - p1.x;
    const double dy = p2.y - p1.y;
    const double chord = std::sqrt(dx * dx + dy * dy);
    const double theta = 4.0 * std::atan(bulge);
    const double half = std::fabs(theta) / 2.0;
    if (chord < 1e-12 || std::fabs(std::sin(half)) < 1e-12) return false;
    const double r = chord / (2.0 * std::sin(half));
    const double ux = dx / chord;
    const double uy = dy / chord;
    const double nx = -uy;
    const double ny = ux;
    const double offset = r * std::cos(half) * (bulge > 0.0 ? 1.0 : -1.0);
    arc->center = Vec2{(p1.x + p2.x) * 0.5 + nx * offset,
                       (p1.y + p2.y) * 0.5 + ny * offset};
    arc->radius = r;
    arc->start = std::atan2(p1.y - arc->center.y, p1.x - arc->center.x);
    arc->sweep = theta;
    return true;
}

bool AngleInSweep(double angle, double start, double sweep) {
    double delta = std::fmod(angle - start, kTwoPi);
    if (delta < 0.0) delta += kTwoPi;
    if (sweep > 0.0) return delta <= sweep + 1e-12;
    return delta >= kTwoPi + sweep - 1e-12 || delta <= 1e-12;
}

double DistancePointToBulgeArc(Vec2 p, Vec2 a, Vec2 b, double bulge) {
    BulgeArc arc;
    if (!MakeBulgeArc(a, b, bulge, &arc)) return DistancePointToSegment(p, a, b);
    const double dx = p.x - arc.center.x;
    const double dy = p.y - arc.center.y;
    const double d = std::hypot(dx, dy);
    if (d < 1e-15) return arc.radius;
    if (AngleInSweep(std::atan2(dy, dx), arc.start, arc.sweep))
        return std::fabs(d - arc.radius);
    const double da = std::hypot(p.x - a.x, p.y - a.y);
    const double db = std::hypot(p.x - b.x, p.y - b.y);
    return da < db ? da : db;
}

}

EditStatus LwPolyline::SetPoints(std::vector<Vec2> pts) {
    if (pts.empty()) return EditStatus::Fail("LwPolyline 至少要一个顶点");
    points_ = std::move(pts);
    MarkModelEdited();
    return EditStatus::Success();
}

Box3 LwPolyline::Bounds() const {
    Box3 box;
    for (const auto& p : points_) box.Add(Vec3{p.x, p.y, elevation_});

    if (!bulges_.empty() && points_.size() >= 2) {
        const std::size_t n = points_.size();
        const std::size_t segs = closed_ ? n : n - 1;
        constexpr double kQuadrants[4] = {0.0, kHalfPi, 2.0 * kHalfPi, 3.0 * kHalfPi};
        for (std::size_t i = 0; i < segs; ++i) {
            const double b = i < bulges_.size() ? bulges_[i] : 0.0;
            BulgeArc arc;
            if (!MakeBulgeArc(points_[i], points_[(i + 1) % n], b, &arc)) continue;
            for (const double q : kQuadrants) {
                if (!AngleInSweep(q, arc.start, arc.sweep)) continue;
                box.Add(Vec3{arc.center.x + arc.radius * std::cos(q),
                             arc.center.y + arc.radius * std::sin(q), elevation_});
            }
        }
    }
    return box;
}

bool LwPolyline::HitTest(const Vec3& point, double tolerance) const {

    if (!(tolerance >= 0.0) || !std::isfinite(tolerance)) return false;
    if (std::abs(point.z - elevation_) > tolerance) return false;
    if (points_.size() < 2) {
        return !points_.empty() &&
               DistancePointToSegment(point.Xy(), points_[0], points_[0]) <= tolerance;
    }
    const std::size_t n = points_.size();
    const std::size_t segs = closed_ ? n : n - 1;
    for (std::size_t i = 0; i < segs; ++i) {
        const Vec2& a = points_[i];
        const Vec2& b = points_[(i + 1) % n];
        const double bulge = i < bulges_.size() ? bulges_[i] : 0.0;
        if (bulge != 0.0) {

            if (DistancePointToBulgeArc(point.Xy(), a, b, bulge) <= tolerance) return true;
        } else if (DistancePointToSegment(point.Xy(), a, b) <= tolerance) {
            return true;
        }
    }
    return false;
}

std::vector<Grip> LwPolyline::Grips() const {
    std::vector<Grip> grips;
    grips.reserve(points_.size());
    for (std::size_t i = 0; i < points_.size(); ++i) {
        grips.push_back(Grip{static_cast<std::uint32_t>(i),
                             Vec3{points_[i].x, points_[i].y, elevation_},
                             "vertex[" + std::to_string(i) + "]"});
    }
    return grips;
}

EditStatus LwPolyline::MoveGrip(std::uint32_t index, const Vec3& to) {
    if (index >= points_.size()) {
        return EditStatus::Fail("LwPolyline 把子序号越界（共 " +
                                std::to_string(points_.size()) + " 枚顶点）");
    }
    points_[index] = Vec2{to.x, to.y};
    MarkModelEdited();
    return EditStatus::Success();
}

EditStatus LwPolyline::Translate(const Vec3& delta) {
    for (auto& p : points_) {
        p.x += delta.x;
        p.y += delta.y;
    }
    elevation_ += delta.z;
    MarkModelEdited();
    return EditStatus::Success();
}

std::string LwPolyline::Describe() const {
    std::ostringstream os;
    os << "LwPolyline h=0x" << std::hex << std::uppercase << HandleId() << std::dec << " "
       << points_.size() << " 顶点";
    if (!points_.empty()) {
        os << std::fixed << std::setprecision(4) << " 首点(" << points_[0].x << ',' << points_[0].y
           << ')';
    }
    return os.str();
}

std::vector<edit::PropertyRow> LwPolyline::CustomProperties() const {

    return {edit::NumberRow("几何", "vertexCount", std::to_string(points_.size()), true),
            edit::BoolRow("几何", "closed", closed_ ? "1" : "0"),
            edit::NumberRow("几何", "constantWidth", edit::FormatNumber(constant_width_)),
            edit::NumberRow("几何", "elevation", edit::FormatNumber(elevation_)),
            edit::NumberRow("几何", "thickness", edit::FormatNumber(thickness_))};
}

EditStatus LwPolyline::Apply(const edit::EditCommand& command) {

    if (command.kind == edit::EditCommandKind::kSetScalar &&
        IsCommonScalarKey(command.key))
        return Entity::Apply(command);

    using K = edit::EditCommandKind;
    if (command.kind == K::kSetPolyline) {

        if (command.points.size() < 2) return EditStatus::Fail("LWPOLYLINE 顶点不足两枚");
        if (!command.bulges.empty() && command.bulges.size() != command.points.size())
            return EditStatus::Fail("LWPOLYLINE 凸度列与顶点列不等长");
        for (const auto& p : command.points) {
            if (!std::isfinite(p.x) || !std::isfinite(p.y))
                return EditStatus::Fail("LWPOLYLINE 顶点非有限");
        }
        for (const double b : command.bulges) {
            if (!std::isfinite(b)) return EditStatus::Fail("LWPOLYLINE 凸度非有限");
        }
        const bool has_start_widths = !command.start_widths.empty();
        const bool has_end_widths = !command.end_widths.empty();
        if (has_start_widths != has_end_widths)
            return EditStatus::Fail("LWPOLYLINE 逐顶点起/终宽列须同时给出");
        if (has_start_widths) {
            if (command.start_widths.size() != command.points.size() ||
                command.end_widths.size() != command.points.size())
                return EditStatus::Fail("LWPOLYLINE 逐顶点宽列与顶点列不等长");
            for (const double w : command.start_widths) {
                if (!std::isfinite(w)) return EditStatus::Fail("LWPOLYLINE 起点宽非有限");
            }
            for (const double w : command.end_widths) {
                if (!std::isfinite(w)) return EditStatus::Fail("LWPOLYLINE 端点宽非有限");
            }
        }
        EditStatus st = SetPoints(command.points);
        if (!st.ok) return st;
        SetBulges(command.bulges);
        if (has_start_widths) {
            SetVertexStartWidths(command.start_widths);
            SetVertexEndWidths(command.end_widths);
        }
        MarkModelEdited();
        return EditStatus::Success();
    }
    if (command.kind != K::kSetScalar) return Entity::Apply(command);
    if (command.key == "constantWidth") {

        if (command.scalar < 0.0) return EditStatus::Fail("统一宽不能为负");
        SetConstantWidth(command.scalar);
        return EditStatus::Success();
    }
    if (command.key == "elevation") {
        SetElevation(command.scalar);
        return EditStatus::Success();
    }
    if (command.key == "thickness") {
        SetThickness(command.scalar);
        return EditStatus::Success();
    }
    if (command.key == "closed") {

        SetClosed(command.scalar != 0.0);
        return EditStatus::Success();
    }
    if (command.key == "vertex.x" || command.key == "vertex.y") {

        if (points_.empty()) return EditStatus::Fail("LWPOLYLINE 没有顶点");
        if (!std::isfinite(command.scalar)) {
            return EditStatus::Fail("LWPOLYLINE 顶点坐标非有限");
        }
        if (command.key == "vertex.x") {
            points_[0].x = command.scalar;
        } else {
            points_[0].y = command.scalar;
        }
        MarkModelEdited();
        return EditStatus::Success();
    }
    return EditStatus::Fail("LWPOLYLINE 不认识数值键: " + command.key);
}

EditStatus LwPolyline::Transform(const Matrix2d& m) {

    std::vector<Vec2> pts;
    pts.reserve(points_.size());
    for (const auto& p : points_) pts.push_back(m.Apply(p));
    EditStatus st = SetPoints(std::move(pts));
    if (!st.ok) return st;
    if (m.IsMirrored() && !bulges_.empty()) {
        std::vector<double> flipped;
        flipped.reserve(bulges_.size());
        for (const double b : bulges_) flipped.push_back(-b);
        SetBulges(std::move(flipped));
    }

    if (constant_width_ != 0.0) SetConstantWidth(constant_width_ * m.AverageScale());
    SetElevation(elevation_);
    return EditStatus::Success();
}

}
