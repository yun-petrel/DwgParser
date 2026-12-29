#include "dwg/core/model/entities/viewport.hpp"

#include <cmath>
#include <iomanip>
#include <sstream>

namespace dwg::core {

Box3 Viewport::Bounds() const {
    Box3 box;
    if (width_ <= 0.0 || height_ <= 0.0) return box;
    box.Add(Vec3{center_.x - width_ / 2.0, center_.y - height_ / 2.0, elevation_});
    box.Add(Vec3{center_.x + width_ / 2.0, center_.y + height_ / 2.0, elevation_});
    return box;
}

bool Viewport::HitTest(const Vec3& point, double tolerance) const {

    if (!(tolerance >= 0.0) || !std::isfinite(tolerance)) return false;
    return Bounds().Contains(point, tolerance);
}

std::vector<Grip> Viewport::Grips() const {

    const double hw = width_ / 2.0;
    const double hh = height_ / 2.0;
    return {
        Grip{0, Vec3{center_.x - hw, center_.y - hh, elevation_}, "corner[0]"},
        Grip{1, Vec3{center_.x + hw, center_.y - hh, elevation_}, "corner[1]"},
        Grip{2, Vec3{center_.x + hw, center_.y + hh, elevation_}, "corner[2]"},
        Grip{3, Vec3{center_.x - hw, center_.y + hh, elevation_}, "corner[3]"},
        Grip{4, Vec3{center_.x, center_.y, elevation_}, "center"},
    };
}

EditStatus Viewport::MoveGrip(std::uint32_t index, const Vec3& to) {
    if (index == 4) {

        return Translate(Vec3{to.x - center_.x, to.y - center_.y, 0.0});
    }
    if (index > 4) return EditStatus::Fail("Viewport 只有 0..4 五枚把子（四角 + 中心）");

    const double sign_x = (index == 0 || index == 3) ? -1.0 : 1.0;
    const double sign_y = (index == 0 || index == 1) ? -1.0 : 1.0;
    const double new_w = std::abs(2.0 * sign_x * (to.x - center_.x));
    const double new_h = std::abs(2.0 * sign_y * (to.y - center_.y));
    if (new_w <= 0.0 || new_h <= 0.0) {
        return EditStatus::Fail("视口宽高拖成非正值");
    }
    SetWidth(new_w);
    SetHeight(new_h);
    return EditStatus::Success();
}

EditStatus Viewport::Translate(const Vec3& delta) {
    SetCenter(Vec2{center_.x + delta.x, center_.y + delta.y});
    elevation_ += delta.z;
    return EditStatus::Success();
}

std::string Viewport::Describe() const {
    std::ostringstream os;
    os << "Viewport h=0x" << std::hex << std::uppercase << HandleId() << std::dec << " ("
       << std::fixed << std::setprecision(4) << center_.x << ',' << center_.y << ") "
       << width_ << 'x' << height_;
    return os.str();
}

std::vector<edit::PropertyRow> Viewport::CustomProperties() const {
    return {edit::NumberRow("视口", "width", edit::FormatNumber(width_)),
            edit::NumberRow("视口", "height", edit::FormatNumber(height_)),
            edit::NumberRow("视口", "elevation", edit::FormatNumber(elevation_)),
            edit::NumberRow("视口", "viewTarget", "(" + edit::FormatNumber(view_target_.x) + ", " +
                                        edit::FormatNumber(view_target_.y) + ")", true)};
}

EditStatus Viewport::Apply(const edit::EditCommand& command) {

    if (command.kind == edit::EditCommandKind::kSetScalar &&
        IsCommonScalarKey(command.key))
        return Entity::Apply(command);

    using K = edit::EditCommandKind;
    if (command.kind != K::kSetScalar) return Entity::Apply(command);
    if (command.key == "width") {

        if (command.scalar <= 0.0) return EditStatus::Fail("视口宽必须为正");
        SetWidth(command.scalar);
        return EditStatus::Success();
    }
    if (command.key == "height") {
        if (command.scalar <= 0.0) return EditStatus::Fail("视口高必须为正");
        SetHeight(command.scalar);
        return EditStatus::Success();
    }
    if (command.key == "elevation") {
        SetElevation(command.scalar);
        return EditStatus::Success();
    }
    return EditStatus::Fail("VIEWPORT 不认识数值键: " + command.key);
}

EditStatus Viewport::Transform(const Matrix2d& m) {

    SetCenter(m.Apply(center_));
    const double scale = m.AverageScale();
    if (scale > 0.0) {
        SetWidth(width_ * scale);
        SetHeight(height_ * scale);
    }

    SetViewTarget(m.ApplyVector(view_target_));
    SetViewDirection(m.ApplyVector(view_direction_));
    return EditStatus::Success();
}

}
