#include "dwg/core/model/entities/arc.hpp"

#include <cmath>
#include <iomanip>
#include <sstream>

namespace dwg::core {
namespace {

constexpr double kTwoPi = 6.283185307179586476925286766559;

}

double Arc::SweepAngle() const noexcept {

    const double s = NormalizeAngle(start_angle_);
    const double e = NormalizeAngle(end_angle_);
    double sweep = e - s;
    if (sweep <= 0.0) sweep += kTwoPi;
    return sweep;
}

Vec3 Arc::StartPoint() const noexcept {
    return Vec3{center_.x + radius_ * std::cos(start_angle_),
                center_.y + radius_ * std::sin(start_angle_), center_.z};
}

Vec3 Arc::EndPoint() const noexcept {
    return Vec3{center_.x + radius_ * std::cos(end_angle_),
                center_.y + radius_ * std::sin(end_angle_), center_.z};
}

Box3 Arc::Bounds() const {
    Box3 box;

    box.Add(StartPoint()).Add(EndPoint());

    const double s = NormalizeAngle(start_angle_);
    const double sweep = SweepAngle();
    constexpr double kQuadrants[4] = {0.0, kTwoPi / 4, kTwoPi / 2, 3 * kTwoPi / 4};
    for (const double q : kQuadrants) {
        double delta = q - s;
        if (delta < 0.0) delta += kTwoPi;
        if (delta <= sweep) {
            box.Add(Vec3{center_.x + radius_ * std::cos(q), center_.y + radius_ * std::sin(q),
                         center_.z});
        }
    }
    return box;
}

bool Arc::HitTest(const Vec3& point, double tolerance) const {

    if (!(tolerance >= 0.0) || !std::isfinite(tolerance)) return false;
    if (std::abs(point.z - center_.z) > tolerance) return false;
    const double dx = point.x - center_.x;
    const double dy = point.y - center_.y;
    const double d = std::sqrt(dx * dx + dy * dy);
    if (std::abs(d - radius_) > tolerance) return false;

    const double angle = NormalizeAngle(std::atan2(dy, dx));
    double delta = angle - NormalizeAngle(start_angle_);
    if (delta < 0.0) delta += kTwoPi;
    if (delta <= SweepAngle() + 1e-12) return true;

    const Vec3 start = StartPoint();
    const Vec3 end = EndPoint();
    const double start_dist = std::hypot(point.x - start.x, point.y - start.y);
    const double end_dist = std::hypot(point.x - end.x, point.y - end.y);
    return start_dist <= tolerance || end_dist <= tolerance;
}

std::vector<Grip> Arc::Grips() const {
    return {Grip{0, center_, "center"},
            Grip{1, StartPoint(), "start"},
            Grip{2, EndPoint(), "end"},
            Grip{3, Vec3{center_.x + radius_, center_.y, center_.z}, "radius"}};
}

EditStatus Arc::MoveGrip(std::uint32_t index, const Vec3& to) {
    switch (index) {
        case 0:
            SetCenter(to);
            return EditStatus::Success();
        case 1: {

            const double a = std::atan2(to.y - center_.y, to.x - center_.x);
            SetAngles(a, end_angle_);
            return EditStatus::Success();
        }
        case 2: {
            const double a = std::atan2(to.y - center_.y, to.x - center_.x);
            SetAngles(start_angle_, a);
            return EditStatus::Success();
        }
        case 3: {
            const double dx = to.x - center_.x;
            const double dy = to.y - center_.y;
            const double r = std::sqrt(dx * dx + dy * dy);
            if (r <= 0.0) return EditStatus::Fail("半径必须为正");
            SetRadius(r);
            return EditStatus::Success();
        }
        default:
            return EditStatus::Fail("Arc 只有 0..3 四枚把子（center/start/end/radius）");
    }
}

EditStatus Arc::Translate(const Vec3& delta) {
    SetCenter(Vec3{center_.x + delta.x, center_.y + delta.y, center_.z + delta.z});
    return EditStatus::Success();
}

std::string Arc::Describe() const {
    std::ostringstream os;
    os << "Arc h=0x" << std::hex << std::uppercase << HandleId() << std::dec << " center=("
       << std::fixed << std::setprecision(4) << center_.x << ',' << center_.y
       << ") r=" << radius_ << " a=[" << start_angle_ << ',' << end_angle_ << ']';
    return os.str();
}

std::vector<edit::PropertyRow> Arc::CustomProperties() const {

    return {edit::NumberRow("几何", "center.x", edit::FormatNumber(center_.x)),
            edit::NumberRow("几何", "center.y", edit::FormatNumber(center_.y)),
            edit::NumberRow("几何", "center.z", edit::FormatNumber(center_.z)),
            edit::NumberRow("几何", "radius", edit::FormatNumber(radius_)),
            edit::AngleRow("几何", "startAngle", start_angle_),
            edit::AngleRow("几何", "endAngle", end_angle_),

            edit::AngleRow("几何", "totalAngle", SweepAngle(), true),
            edit::DerivedRow("几何", "arcLength", ArcLength()),
            edit::NumberRow("几何", "thickness", edit::FormatNumber(thickness_))};
}

double Arc::ArcLength() const noexcept {
    return radius_ * SweepAngle();
}

EditStatus Arc::Apply(const edit::EditCommand& command) {

    if (command.kind == edit::EditCommandKind::kSetScalar &&
        IsCommonScalarKey(command.key))
        return Entity::Apply(command);

    if (command.kind == edit::EditCommandKind::kSetScalar) {

        if (command.key == "center.x" || command.key == "center.y" || command.key == "center.z") {
            Vec3 c = center_;
            if (command.key == "center.x") c.x = command.scalar;
            if (command.key == "center.y") c.y = command.scalar;
            if (command.key == "center.z") c.z = command.scalar;
            SetCenter(c);
            return EditStatus::Success();
        }
        if (command.key == "radius") {
            if (command.scalar <= 0.0) return EditStatus::Fail("弧半径必须为正");
            SetRadius(command.scalar);
            return EditStatus::Success();
        }

        if (command.key == "startAngle") {
            SetAngles(command.scalar, end_angle_);
            return EditStatus::Success();
        }
        if (command.key == "endAngle") {
            SetAngles(start_angle_, command.scalar);
            return EditStatus::Success();
        }
        if (command.key == "thickness") {
            SetThickness(command.scalar);
            return EditStatus::Success();
        }
        return EditStatus::Fail("ARC 不认识数值键: " + command.key);
    }
    return Entity::Apply(command);
}

EditStatus Arc::Transform(const Matrix2d& m) {
    const double scale = m.AverageScale();
    if (!(scale > 0.0)) return EditStatus::Fail("变换把弧压成了点/线（缩放因子为 0）");

    SetCenter(m.Apply(center_));
    SetRadius(radius_ * scale);

    const double rot = m.RotationAngle();
    if (m.IsMirrored()) {
        SetAngles(-end_angle_ + rot, -start_angle_ + rot);
    } else {
        SetAngles(start_angle_ + rot, end_angle_ + rot);
    }
    SetExtrusion(m.ApplyVector(extrusion_));
    return EditStatus::Success();
}

}
