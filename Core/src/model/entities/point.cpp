#include "dwg/core/model/entities/point.hpp"

#include <cmath>
#include <iomanip>
#include <sstream>

namespace dwg::core {

Box3 Point::Bounds() const {

    Box3 box;
    box.Add(position_);
    return box;
}

bool Point::HitTest(const Vec3& point, double tolerance) const {

    if (!(tolerance >= 0.0) || !std::isfinite(tolerance)) return false;
    const double dx = point.x - position_.x;
    const double dy = point.y - position_.y;
    const double dz = point.z - position_.z;
    return dx * dx + dy * dy + dz * dz <= tolerance * tolerance;
}

std::vector<Grip> Point::Grips() const { return {Grip{0, position_, "position"}}; }

EditStatus Point::MoveGrip(std::uint32_t index, const Vec3& to) {
    if (index != 0) return EditStatus::Fail("Point 只有 0 号把子（position）");
    SetPosition(to);
    return EditStatus::Success();
}

EditStatus Point::Translate(const Vec3& delta) {
    SetPosition(Vec3{position_.x + delta.x, position_.y + delta.y, position_.z + delta.z});
    return EditStatus::Success();
}

std::string Point::Describe() const {
    std::ostringstream os;
    os << "Point h=0x" << std::hex << std::uppercase << HandleId() << std::dec << " ("
       << std::fixed << std::setprecision(4) << position_.x << ',' << position_.y << ')';
    return os.str();
}

std::vector<edit::PropertyRow> Point::CustomProperties() const {
    return {edit::NumberRow("几何", "x", edit::FormatNumber(position_.x)),
            edit::NumberRow("几何", "y", edit::FormatNumber(position_.y)),
            edit::NumberRow("几何", "z", edit::FormatNumber(position_.z)),
            edit::NumberRow("几何", "thickness", edit::FormatNumber(thickness_))};
}

EditStatus Point::Apply(const edit::EditCommand& command) {

    if (command.kind == edit::EditCommandKind::kSetScalar &&
        IsCommonScalarKey(command.key))
        return Entity::Apply(command);

    if (command.kind == edit::EditCommandKind::kSetScalar) {
        if (command.key == "x" || command.key == "y" || command.key == "z") {
            Vec3 p = position_;
            if (command.key == "x") p.x = command.scalar;
            if (command.key == "y") p.y = command.scalar;
            if (command.key == "z") p.z = command.scalar;
            SetPosition(p);
            return EditStatus::Success();
        }
        if (command.key == "thickness") {
            SetThickness(command.scalar);
            return EditStatus::Success();
        }
        return EditStatus::Fail("POINT 不认识数值键: " + command.key);
    }
    return Entity::Apply(command);
}

EditStatus Point::Transform(const Matrix2d& m) {

    SetPosition(m.Apply(position_));
    return EditStatus::Success();
}

}
