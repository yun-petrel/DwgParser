#include "dwg/core/model/entities/tolerance.hpp"

#include <cmath>
#include <iomanip>
#include <sstream>

namespace dwg::core {

Box3 Tolerance::Bounds() const {

    Box3 box;
    box.Add(Vec3{insertion_.x, insertion_.y, elevation_});
    return box;
}

bool Tolerance::HitTest(const Vec3& point, double tolerance) const {

    if (!(tolerance >= 0.0) || !std::isfinite(tolerance)) return false;
    const double dx = point.x - insertion_.x;
    const double dy = point.y - insertion_.y;
    const double dz = point.z - elevation_;
    return dx * dx + dy * dy + dz * dz <= tolerance * tolerance;
}

std::vector<Grip> Tolerance::Grips() const {
    return {Grip{0, Vec3{insertion_.x, insertion_.y, elevation_}, "insertion"}};
}

EditStatus Tolerance::MoveGrip(std::uint32_t index, const Vec3& to) {
    if (index != 0) return EditStatus::Fail("Tolerance 只有 0 号把子（insertion）");
    SetInsertion(Vec2{to.x, to.y});
    SetElevation(to.z);
    return EditStatus::Success();
}

EditStatus Tolerance::Translate(const Vec3& delta) {
    SetInsertion(Vec2{insertion_.x + delta.x, insertion_.y + delta.y});
    SetElevation(elevation_ + delta.z);
    return EditStatus::Success();
}

std::string Tolerance::Describe() const {
    std::ostringstream os;
    os << "Tolerance h=0x" << std::hex << std::uppercase << HandleId() << std::dec << " @("
       << std::fixed << std::setprecision(4) << insertion_.x << ',' << insertion_.y << ") \""
       << content_ << '"';
    return os.str();
}

std::vector<edit::PropertyRow> Tolerance::CustomProperties() const {
    return {edit::TextRow("公差", "content", content_, false),
            edit::NumberRow("公差", "elevation", edit::FormatNumber(elevation_)),
            edit::NumberRow("公差", "direction", "(" + edit::FormatNumber(direction_.x) + ", " +
                                       edit::FormatNumber(direction_.y) + ")", true)};
}

EditStatus Tolerance::Apply(const edit::EditCommand& command) {

    if (command.kind == edit::EditCommandKind::kSetScalar &&
        IsCommonScalarKey(command.key))
        return Entity::Apply(command);

    using K = edit::EditCommandKind;
    if (command.kind == K::kSetText) {
        if (command.key != "content")
            return EditStatus::Fail("TOLERANCE 不认识文本键: " + command.key);
        SetContent(command.text);
        return EditStatus::Success();
    }
    if (command.kind != K::kSetScalar) return Entity::Apply(command);
    if (command.key == "elevation") {
        SetElevation(command.scalar);
        return EditStatus::Success();
    }
    return EditStatus::Fail("TOLERANCE 不认识数值键: " + command.key);
}

EditStatus Tolerance::Transform(const Matrix2d& m) {

    SetInsertion(m.Apply(insertion_));
    SetDirection(m.ApplyVector(direction_));
    SetNormal(m.ApplyVector(normal_));
    return EditStatus::Success();
}

}
