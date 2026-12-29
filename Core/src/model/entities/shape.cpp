#include "dwg/core/model/entities/shape.hpp"

#include <cmath>
#include <iomanip>
#include <sstream>

namespace dwg::core {
namespace {

std::string Hex(EntityHandle h) {
    std::ostringstream os;
    os << std::hex << std::uppercase << h;
    return os.str();
}

std::string FormatPoint(const Vec3& p) {
    std::ostringstream os;
    os << std::fixed << std::setprecision(4) << p.x << ',' << p.y;
    return os.str();
}

double WidthMagnitude(double wf) {
    return (std::isfinite(wf) && wf != 0.0) ? std::abs(wf) : 1.0;
}

double MirrorWidthFactor(double wf) {
    const double clean = (std::isfinite(wf) && wf != 0.0) ? wf : 1.0;
    return -clean;
}

}

Box3 Shape::Bounds() const {

    Box3 box;
    const double w = size_ * WidthMagnitude(width_factor_);
    const double h = size_;
    if (w <= 0.0 && h <= 0.0) return box;
    const double cos_r = std::cos(rotation_);
    const double sin_r = std::sin(rotation_);
    const Vec2 corners[4] = {
        Vec2{insertion_.x, insertion_.y},
        Vec2{insertion_.x + w * cos_r, insertion_.y + w * sin_r},
        Vec2{insertion_.x - h * sin_r, insertion_.y + h * cos_r},
        Vec2{insertion_.x - h * sin_r + w * cos_r, insertion_.y + h * cos_r + w * sin_r},
    };
    for (const auto& c : corners) box.Add(Vec3{c.x, c.y, insertion_.z});
    return box;
}

bool Shape::HitTest(const Vec3& point, double tolerance) const {

    if (!(tolerance >= 0.0) || !std::isfinite(tolerance)) return false;
    const double cos_r = std::cos(-rotation_);
    const double sin_r = std::sin(-rotation_);
    const double dx = point.x - insertion_.x;
    const double dy = point.y - insertion_.y;
    const double lx = dx * cos_r - dy * sin_r;
    const double ly = dx * sin_r + dy * cos_r;
    if (std::abs(point.z - insertion_.z) > tolerance) return false;
    const double w = size_ * WidthMagnitude(width_factor_);
    const double h = size_;
    return lx >= -tolerance && lx <= w + tolerance && ly >= -tolerance && ly <= h + tolerance;
}

std::vector<Grip> Shape::Grips() const {
    return {Grip{0, insertion_, "insertion"}};
}

EditStatus Shape::MoveGrip(std::uint32_t index, const Vec3& to) {
    if (index != 0) return EditStatus::Fail("SHAPE 只有 0 号把子（insertion）");
    SetInsertion(to);
    return EditStatus::Success();
}

EditStatus Shape::Translate(const Vec3& delta) {
    SetInsertion(Vec3{insertion_.x + delta.x, insertion_.y + delta.y, insertion_.z + delta.z});
    return EditStatus::Success();
}

EditStatus Shape::Transform(const Matrix2d& m) {

    SetInsertion(m.Apply(insertion_));
    const double scale = m.AverageScale();
    if (scale > 0.0) SetSize(size_ * scale);
    if (m.IsMirrored()) {
        SetRotation(-rotation_ + m.RotationAngle());
        SetWidthFactor(MirrorWidthFactor(width_factor_));
    } else {
        SetRotation(rotation_ + m.RotationAngle());
    }
    return EditStatus::Success();
}

std::vector<edit::PropertyRow> Shape::CustomProperties() const {
    return {edit::NumberRow("形状", "shape_id", edit::FormatNumber(shape_id_)),
            edit::NumberRow("形状", "height", edit::FormatNumber(size_)),
            edit::AngleRow("形状", "rotation", rotation_),
            edit::NumberRow("形状", "widthFactor", edit::FormatNumber(width_factor_))};
}

EditStatus Shape::Apply(const edit::EditCommand& command) {
    using K = edit::EditCommandKind;
    if (command.kind == K::kSetScalar && IsCommonScalarKey(command.key))
        return Entity::Apply(command);

    if (command.kind == K::kSetText) {
        return EditStatus::Fail("SHAPE 不认识文本键: " + command.key);
    }
    if (command.kind == K::kSetScalar) {
        if (command.key == "shape_id") {
            SetShapeId(static_cast<std::int16_t>(command.scalar));
            return EditStatus::Success();
        }
        if (command.key == "height") { SetSize(command.scalar); return EditStatus::Success(); }
        if (command.key == "rotation") { SetRotation(command.scalar); return EditStatus::Success(); }
        if (command.key == "widthFactor") { SetWidthFactor(command.scalar); return EditStatus::Success(); }
        if (command.key == "oblique") { SetObliqueAngle(command.scalar); return EditStatus::Success(); }
        return EditStatus::Fail("SHAPE 不认识数值键: " + command.key);
    }
    return Entity::Apply(command);
}

std::string Shape::Describe() const {
    std::ostringstream os;
    os << TypeName() << " h=0x" << Hex(HandleId()) << " shape_id=" << shape_id_ << " @("
       << FormatPoint(insertion_) << ") size=" << std::fixed << std::setprecision(4) << size_;
    return os.str();
}

}
