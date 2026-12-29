#include "dwg/core/model/entities/insert.hpp"

#include <cmath>
#include <iomanip>
#include <sstream>

namespace dwg::core {

Box3 Insert::Bounds() const {

    Box3 box;
    box.Add(position_);
    if (is_minsert_ && num_cols_ > 0 && num_rows_ > 0 &&
        (col_spacing_ > 0.0 || row_spacing_ > 0.0)) {
        const double w = static_cast<double>(num_cols_ - 1) * col_spacing_;
        const double h = static_cast<double>(num_rows_ - 1) * row_spacing_;

        const double cos_r = std::cos(rotation_);
        const double sin_r = std::sin(rotation_);
        box.Add(Vec3{position_.x + w * cos_r - h * sin_r,
                     position_.y + w * sin_r + h * cos_r, position_.z});
    }
    return box;
}

bool Insert::HitTest(const Vec3& point, double tolerance) const {

    if (!(tolerance >= 0.0) || !std::isfinite(tolerance)) return false;
    const double dx = point.x - position_.x;
    const double dy = point.y - position_.y;
    const double dz = point.z - position_.z;

    if (is_minsert_ && num_cols_ > 0 && num_rows_ > 0 &&
        (col_spacing_ > 0.0 || row_spacing_ > 0.0)) {
        const double cos_r = std::cos(rotation_);
        const double sin_r = std::sin(rotation_);
        const double lx = dx * cos_r + dy * sin_r;
        const double ly = -dx * sin_r + dy * cos_r;
        const auto nearest_offset = [](double v, double spacing, int count) {
            if (spacing == 0.0 || count <= 1) return 0.0;
            double k = std::round(v / spacing);
            const double last = static_cast<double>(count - 1);
            if (k < 0.0) k = 0.0;
            if (k > last) k = last;
            return k * spacing;
        };
        const double ox = nearest_offset(lx, col_spacing_, num_cols_);
        const double oy = nearest_offset(ly, row_spacing_, num_rows_);
        const double ex = lx - ox;
        const double ey = ly - oy;
        return std::sqrt(ex * ex + ey * ey + dz * dz) <= tolerance;
    }
    return std::sqrt(dx * dx + dy * dy + dz * dz) <= tolerance;
}

std::vector<Grip> Insert::Grips() const {
    return {Grip{0, position_, "insertion"}};
}

EditStatus Insert::MoveGrip(std::uint32_t index, const Vec3& to) {
    if (index != 0) return EditStatus::Fail("Insert 只有 0 一枚把子（insertion）");
    SetPosition(to);
    return EditStatus::Success();
}

EditStatus Insert::Translate(const Vec3& delta) {
    SetPosition(Vec3{position_.x + delta.x, position_.y + delta.y, position_.z + delta.z});
    return EditStatus::Success();
}

std::string Insert::Describe() const {
    std::ostringstream os;
    os << (is_minsert_ ? "MInsert" : "Insert") << " h=0x" << std::hex << std::uppercase
       << HandleId() << std::dec << " (" << std::fixed << std::setprecision(4) << position_.x
       << ',' << position_.y << ") rot=" << rotation_;
    return os.str();
}

std::vector<edit::PropertyRow> Insert::CustomProperties() const {
    return {edit::NumberRow("位置", "x", edit::FormatNumber(position_.x)),
            edit::NumberRow("位置", "y", edit::FormatNumber(position_.y)),
            edit::NumberRow("位置", "z", edit::FormatNumber(position_.z)),
            edit::AngleRow("变换", "rotation", rotation_),
            edit::NumberRow("变换", "scaleX", edit::FormatNumber(scale_x_)),
            edit::NumberRow("变换", "scaleY", edit::FormatNumber(scale_y_)),
            edit::NumberRow("变换", "scaleZ", edit::FormatNumber(scale_z_))};
}

EditStatus Insert::Apply(const edit::EditCommand& command) {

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
        if (command.key == "rotation") {
            SetRotation(command.scalar);
            return EditStatus::Success();
        }
        if (command.key == "scaleX" || command.key == "scaleY" || command.key == "scaleZ") {

            if (command.scalar == 0.0)
                return EditStatus::Fail("INSERT 缩放不能为 0（会把块压成退化几何）");
            double sx = scale_x_, sy = scale_y_, sz = scale_z_;
            if (command.key == "scaleX") sx = command.scalar;
            if (command.key == "scaleY") sy = command.scalar;
            if (command.key == "scaleZ") sz = command.scalar;
            SetScale(sx, sy, sz);
            return EditStatus::Success();
        }
        return EditStatus::Fail("INSERT 不认识数值键: " + command.key);
    }
    return Entity::Apply(command);
}

EditStatus Insert::Transform(const Matrix2d& m) {

    SetPosition(m.Apply(position_));
    if (m.IsMirrored()) {

        SetRotation(m.RotationAngle() - rotation_);
        SetScale(-ScaleX(), ScaleY(), ScaleZ());
    } else {
        SetRotation(rotation_ + m.RotationAngle());
    }

    const double mx = m.XAxisScale();
    const double my = m.YAxisScale();
    if (mx > 0.0 && my > 0.0) SetScale(ScaleX() * mx, ScaleY() * my, ScaleZ() * m.AverageScale());
    return EditStatus::Success();
}

}
