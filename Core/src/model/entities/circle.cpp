#include "dwg/core/model/entities/circle.hpp"

#include <cmath>
#include <iomanip>
#include <sstream>

namespace dwg::core {

Box3 Circle::Bounds() const {
    Box3 box;
    box.Add(Vec3{center_.x - radius_, center_.y - radius_, center_.z});
    box.Add(Vec3{center_.x + radius_, center_.y + radius_, center_.z});
    return box;
}

bool Circle::HitTest(const Vec3& point, double tolerance) const {

    if (!(tolerance >= 0.0) || !std::isfinite(tolerance)) return false;
    if (std::abs(point.z - center_.z) > tolerance) return false;
    const double dx = point.x - center_.x;
    const double dy = point.y - center_.y;
    const double d = std::sqrt(dx * dx + dy * dy);

    return std::abs(d - radius_) <= tolerance;
}

std::vector<Grip> Circle::Grips() const {

    return {Grip{0, center_, "center"},
            Grip{1, Vec3{center_.x + radius_, center_.y, center_.z}, "radius"},
            Grip{2, Vec3{center_.x, center_.y + radius_, center_.z}, "radius"},
            Grip{3, Vec3{center_.x - radius_, center_.y, center_.z}, "radius"},
            Grip{4, Vec3{center_.x, center_.y - radius_, center_.z}, "radius"}};
}

EditStatus Circle::MoveGrip(std::uint32_t index, const Vec3& to) {
    switch (index) {
        case 0:
            SetCenter(to);
            return EditStatus::Success();
        case 1:
        case 2:
        case 3:
        case 4: {

            const double dx = to.x - center_.x;
            const double dy = to.y - center_.y;
            const double r = std::sqrt(dx * dx + dy * dy);
            if (r <= 0.0) return EditStatus::Fail("半径必须为正");
            SetRadius(r);
            return EditStatus::Success();
        }
        default:
            return EditStatus::Fail("Circle 只有 0-4 五枚把子（center/quadrant×4）");
    }
}

EditStatus Circle::Translate(const Vec3& delta) {
    SetCenter(Vec3{center_.x + delta.x, center_.y + delta.y, center_.z + delta.z});
    return EditStatus::Success();
}

std::string Circle::Describe() const {
    std::ostringstream os;
    os << "Circle h=0x" << std::hex << std::uppercase << HandleId() << std::dec << " center=("
       << std::fixed << std::setprecision(4) << center_.x << ',' << center_.y
       << ") r=" << radius_;
    return os.str();
}

std::vector<edit::PropertyRow> Circle::CustomProperties() const {

    return {edit::NumberRow("几何", "center", "(" + edit::FormatNumber(center_.x) + ", " +
                                   edit::FormatNumber(center_.y) + ")", true),

            edit::NumberRow("几何", "center.x", edit::FormatNumber(center_.x)),
            edit::NumberRow("几何", "center.y", edit::FormatNumber(center_.y)),
            edit::NumberRow("几何", "center.z", edit::FormatNumber(center_.z)),
            edit::NumberRow("几何", "radius", edit::FormatNumber(radius_)),
            edit::DerivedRow("几何", "diameter", Diameter()),
            edit::DerivedRow("几何", "circumference", Circumference()),
            edit::DerivedRow("几何", "area", Area()),
            edit::NumberRow("几何", "thickness", edit::FormatNumber(thickness_))};
}

double Circle::Circumference() const noexcept {
    constexpr double kTwoPi = 6.283185307179586476925286766559;
    return kTwoPi * radius_;
}

double Circle::Area() const noexcept {
    constexpr double kPi = 3.141592653589793238462643383279;
    return kPi * radius_ * radius_;
}

EditStatus Circle::Apply(const edit::EditCommand& command) {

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
            if (command.scalar <= 0.0) return EditStatus::Fail("圆半径必须为正");
            SetRadius(command.scalar);
            return EditStatus::Success();
        }
        if (command.key == "thickness") {
            SetThickness(command.scalar);
            return EditStatus::Success();
        }
        return EditStatus::Fail("CIRCLE 不认识数值键: " + command.key);
    }
    return Entity::Apply(command);
}

EditStatus Circle::Transform(const Matrix2d& m) {

    const double scale = m.AverageScale();
    if (!(scale > 0.0)) return EditStatus::Fail("变换把圆压成了点/线（缩放因子为 0）");
    SetCenterRadius(m.Apply(center_), radius_ * scale);

    SetExtrusion(m.ApplyVector(extrusion_));
    return EditStatus::Success();
}

}
