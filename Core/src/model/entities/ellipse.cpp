#include "dwg/core/model/entities/ellipse.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

#include "dwg/core/model/geometry.hpp"

namespace dwg::core {
namespace {

constexpr double kGripEps = 1e-12;

Vec3 EllipseParamPoint(double a, double b, double t) {
    return Vec3{a * std::cos(t), b * std::sin(t), 0.0};
}

[[nodiscard]] double Length3(const Vec3& v) noexcept {
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}

[[nodiscard]] Vec3 Cross3(const Vec3& a, const Vec3& b) noexcept {
    return Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

[[nodiscard]] bool MinorUnit(const Vec3& major, const Vec3& normal, Vec3& out) noexcept {
    const double nlen = Length3(normal);
    const Vec3 n = nlen > kGripEps ? Vec3{normal.x / nlen, normal.y / nlen, normal.z / nlen}
                                   : Vec3{0.0, 0.0, 1.0};
    const Vec3 c = Cross3(n, major);
    const double clen = Length3(c);
    if (clen <= kGripEps) return false;
    out = Vec3{c.x / clen, c.y / clen, c.z / clen};
    return true;
}

}

namespace {

constexpr double kEllipseTwoPi = 6.28318530717958647692;

[[nodiscard]] double EllipseDist2(const Vec2& a, const Vec2& b, const Vec2& p, double t) {
    const double ct = std::cos(t);
    const double st = std::sin(t);
    const double dx = a.x * ct + b.x * st - p.x;
    const double dy = a.y * ct + b.y * st - p.y;
    return dx * dx + dy * dy;
}

[[nodiscard]] double EllipseStationary(const Vec2& a, const Vec2& b, const Vec2& p, double t) {
    const double ct = std::cos(t);
    const double st = std::sin(t);
    const double dx = a.x * ct + b.x * st - p.x;
    const double dy = a.y * ct + b.y * st - p.y;
    const double tx = -a.x * st + b.x * ct;
    const double ty = -a.y * st + b.y * ct;
    return dx * tx + dy * ty;
}

}

Box3 Ellipse::Bounds() const {

    const double a = std::sqrt(major_axis_.x * major_axis_.x + major_axis_.y * major_axis_.y +
                               major_axis_.z * major_axis_.z);
    const double b = a * axis_ratio_;
    if (a <= 0.0) {
        Box3 box;
        box.Add(Vec3{center_.x, center_.y, elevation_});
        return box;
    }
    const double theta = std::atan2(major_axis_.y, major_axis_.x);
    const double cos_t = std::cos(theta);
    const double sin_t = std::sin(theta);

    Box3 box;

    const double half_x = std::sqrt(a * a * cos_t * cos_t + b * b * sin_t * sin_t);
    const double half_y = std::sqrt(a * a * sin_t * sin_t + b * b * cos_t * cos_t);
    box.Add(Vec3{center_.x - half_x, center_.y - half_y, elevation_});
    box.Add(Vec3{center_.x + half_x, center_.y + half_y, elevation_});
    return box;
}

bool Ellipse::HitTest(const Vec3& point, double tolerance) const {

    if (!(tolerance >= 0.0) || !std::isfinite(tolerance)) return false;
    if (std::abs(point.z - elevation_) > tolerance) return false;
    const double major_len =
        std::sqrt(major_axis_.x * major_axis_.x + major_axis_.y * major_axis_.y);
    if (!(major_len > 0.0) || !std::isfinite(major_len)) return false;
    const double ratio =
        (axis_ratio_ > 0.0 && std::isfinite(axis_ratio_)) ? axis_ratio_ : 1.0;
    const Vec2 a_vec{major_axis_.x, major_axis_.y};
    const Vec2 b_vec{-major_axis_.y * ratio, major_axis_.x * ratio};
    const Vec2 p{point.x - center_.x, point.y - center_.y};

    double lo = 0.0;
    double span = kEllipseTwoPi;
    const double t0 = start_angle_;
    const double t1 = end_angle_;
    if (std::isfinite(t0) && std::isfinite(t1) && t1 > t0) {
        const double raw_span = t1 - t0;
        span = raw_span >= kEllipseTwoPi ? kEllipseTwoPi : raw_span;
        lo = t0;
    }
    const double hi = lo + span;

    double best2 = std::min(EllipseDist2(a_vec, b_vec, p, lo),
                            EllipseDist2(a_vec, b_vec, p, hi));
    const int samples =
        std::max(16, static_cast<int>(std::ceil(span / (kEllipseTwoPi / 64.0))));
    double prev_t = lo;
    double prev_f = EllipseStationary(a_vec, b_vec, p, prev_t);
    for (int i = 1; i <= samples; ++i) {
        const double t = (i == samples) ? hi
                                        : lo + span * static_cast<double>(i) / samples;
        const double f = EllipseStationary(a_vec, b_vec, p, t);
        if (f == 0.0) {

            best2 = std::min(best2, EllipseDist2(a_vec, b_vec, p, t));
        } else if ((prev_f < 0.0 && f > 0.0) || (prev_f > 0.0 && f < 0.0)) {
            double l = prev_t;
            double r = t;
            double fl = prev_f;
            for (int k = 0; k < 60 && (r - l) > 1e-15 * (1.0 + std::abs(l)); ++k) {
                const double mid = 0.5 * (l + r);
                const double fm = EllipseStationary(a_vec, b_vec, p, mid);
                if ((fl <= 0.0 && fm <= 0.0) || (fl >= 0.0 && fm >= 0.0)) {
                    l = mid;
                    fl = fm;
                } else {
                    r = mid;
                }
            }
            best2 = std::min(best2, EllipseDist2(a_vec, b_vec, p, 0.5 * (l + r)));
        }
        prev_t = t;
        prev_f = f;
    }
    return best2 <= tolerance * tolerance;
}

std::vector<Grip> Ellipse::Grips() const {

    const Vec3 center{center_.x, center_.y, elevation_};
    std::vector<Grip> grips;
    grips.push_back(Grip{0, Vec3{center.x + major_axis_.x, center.y + major_axis_.y,
                                 center.z + major_axis_.z},
                         "major"});
    grips.push_back(Grip{1, center, "center"});
    grips.push_back(Grip{2, Vec3{center.x - major_axis_.x, center.y - major_axis_.y,
                                 center.z - major_axis_.z},
                         "major"});

    Vec3 mu{};
    const double major_len = Length3(major_axis_);
    const double minor_len = major_len * axis_ratio_;
    if (major_len > kGripEps && minor_len > kGripEps && MinorUnit(major_axis_, extrusion_, mu)) {
        const Vec3 mv{mu.x * minor_len, mu.y * minor_len, mu.z * minor_len};
        grips.push_back(Grip{3, Vec3{center.x + mv.x, center.y + mv.y, center.z + mv.z},
                             "minor"});
        grips.push_back(Grip{4, Vec3{center.x - mv.x, center.y - mv.y, center.z - mv.z},
                             "minor"});
    }
    return grips;
}

EditStatus Ellipse::MoveGrip(std::uint32_t index, const Vec3& to) {
    switch (index) {
        case 0: {

            SetMajorAxis(Vec3{to.x - center_.x, to.y - center_.y, to.z - elevation_});
            return EditStatus::Success();
        }
        case 1:
            SetCenter(Vec2{to.x, to.y});
            SetElevation(to.z);
            return EditStatus::Success();
        case 2: {

            SetMajorAxis(Vec3{center_.x - to.x, center_.y - to.y, elevation_ - to.z});
            return EditStatus::Success();
        }
        case 3:
        case 4: {

            const double major_len = Length3(major_axis_);
            Vec3 mu{};
            if (major_len <= kGripEps || !MinorUnit(major_axis_, extrusion_, mu)) {
                return EditStatus::Fail("椭圆长轴为零或法向退化：短轴夹点无从定比");
            }
            const Vec3 d{to.x - center_.x, to.y - center_.y, to.z - elevation_};
            const double proj = d.x * mu.x + d.y * mu.y + d.z * mu.z;
            const double minor_len = std::abs(proj);
            if (minor_len <= kGripEps) {
                return EditStatus::Fail("短轴长度为零：椭圆会塌成一线，拒改");
            }
            double ratio = minor_len / major_len;
            if (ratio > 1.0) ratio = 1.0;
            SetAxisRatio(ratio);
            return EditStatus::Success();
        }
        default:
            return EditStatus::Fail("Ellipse 只有 0-4 五枚把子（major+/center/major-/minor±）");
    }
}

EditStatus Ellipse::Translate(const Vec3& delta) {
    SetCenter(Vec2{center_.x + delta.x, center_.y + delta.y});
    SetElevation(elevation_ + delta.z);
    return EditStatus::Success();
}

std::string Ellipse::Describe() const {
    std::ostringstream os;
    os << "Ellipse h=0x" << std::hex << std::uppercase << HandleId() << std::dec << " c("
       << std::fixed << std::setprecision(4) << center_.x << ',' << center_.y << ") ratio="
       << axis_ratio_;
    return os.str();
}

namespace {

double MajorLength(const Vec3& axis) noexcept {
    return std::sqrt(axis.x * axis.x + axis.y * axis.y + axis.z * axis.z);
}

}

std::vector<edit::PropertyRow> Ellipse::CustomProperties() const {

    const double major = MajorLength(major_axis_);

    return {edit::NumberRow("几何", "center.x", edit::FormatNumber(center_.x)),
            edit::NumberRow("几何", "center.y", edit::FormatNumber(center_.y)),
            edit::NumberRow("几何", "center.z", edit::FormatNumber(elevation_)),
            edit::NumberRow("几何", "majorRadius", edit::FormatNumber(major)),
            edit::NumberRow("几何", "minorRadius", edit::FormatNumber(major * axis_ratio_)),
            edit::NumberRow("几何", "axisRatio", edit::FormatNumber(axis_ratio_)),
            edit::NumberRow("几何", "elevation", edit::FormatNumber(elevation_)),
            edit::AngleRow("几何", "startAngle", start_angle_),
            edit::AngleRow("几何", "endAngle", end_angle_)};
}

EditStatus Ellipse::Apply(const edit::EditCommand& command) {

    if (command.kind == edit::EditCommandKind::kSetScalar &&
        IsCommonScalarKey(command.key))
        return Entity::Apply(command);

    if (command.kind == edit::EditCommandKind::kSetScalar) {

        if (command.key == "center.x" || command.key == "center.y" ||
            command.key == "center.z") {
            if (command.key == "center.x") SetCenter(Vec2{command.scalar, center_.y});
            if (command.key == "center.y") SetCenter(Vec2{center_.x, command.scalar});
            if (command.key == "center.z") SetElevation(command.scalar);
            return EditStatus::Success();
        }
        if (command.key == "axisRatio") {
            if (command.scalar <= 0.0) return EditStatus::Fail("椭圆短长轴比必须为正");
            SetAxisRatio(command.scalar);
            return EditStatus::Success();
        }
        if (command.key == "elevation") {
            SetElevation(command.scalar);
            return EditStatus::Success();
        }
        if (command.key == "startAngle") {
            SetStartAngle(command.scalar);
            return EditStatus::Success();
        }
        if (command.key == "endAngle") {
            SetEndAngle(command.scalar);
            return EditStatus::Success();
        }
        if (command.key == "majorRadius") {

            if (!(command.scalar > 0.0))
                return EditStatus::Fail("椭圆长半径必须为正");
            const double len = MajorLength(major_axis_);
            if (len <= 0.0)
                return EditStatus::Fail("椭圆长轴为零：长半径无从定向，拒改");
            const double k = command.scalar / len;
            SetMajorAxis(Vec3{major_axis_.x * k, major_axis_.y * k, major_axis_.z * k});
            return EditStatus::Success();
        }
        if (command.key == "minorRadius") {

            if (!(command.scalar > 0.0))
                return EditStatus::Fail("椭圆短半径必须为正");
            const double len = MajorLength(major_axis_);
            if (len <= 0.0)
                return EditStatus::Fail("椭圆长轴为零：短半径无从换算比例，拒改");
            SetAxisRatio(command.scalar / len);
            return EditStatus::Success();
        }
        return EditStatus::Fail("ELLIPSE 不认识数值键: " + command.key);
    }
    return Entity::Apply(command);
}

EditStatus Ellipse::Transform(const Matrix2d& m) {

    SetCenter(m.Apply(center_));
    const Vec2 major{major_axis_.x, major_axis_.y};
    const Vec2 rotated = m.ApplyVector(major);
    SetMajorAxis(Vec3{rotated.x, rotated.y, major_axis_.z});

    const double x_scale = m.XAxisScale();
    const double y_scale = m.YAxisScale();
    double ratio = axis_ratio_;
    if (x_scale > 0.0 && y_scale > 0.0) {

        ratio = axis_ratio_ * (y_scale / x_scale);
    }
    SetAxisRatio(ratio);

    const double rot = m.RotationAngle();
    if (m.IsMirrored()) {
        SetStartAngle(-end_angle_ + rot);
        SetEndAngle(-start_angle_ + rot);
    } else {
        SetStartAngle(start_angle_ + rot);
        SetEndAngle(end_angle_ + rot);
    }
    SetExtrusion(m.ApplyVector(extrusion_));
    return EditStatus::Success();
}

}
