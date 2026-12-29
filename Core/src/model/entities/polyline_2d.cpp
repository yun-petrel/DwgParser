#include "dwg/core/model/entities/polyline_2d.hpp"

#include <cmath>
#include <iomanip>
#include <sstream>

namespace dwg::core {

Box3 Polyline2d::Bounds() const {
    return Box3{};
}

bool Polyline2d::HitTest(const Vec3& , double ) const {
    return false;
}

EditStatus Polyline2d::Translate(const Vec3& ) {

    return EditStatus::Fail("Polyline2D 的平移需联动顶点帧（句柄流面 M3 落地后开放）");
}

std::string Polyline2d::Describe() const {
    std::ostringstream os;
    os << "Polyline2D h=0x" << std::hex << std::uppercase << HandleId() << std::dec << " "
       << num_owned_ << " 顶点";
    return os.str();
}

Box3 Vertex2d::Bounds() const {
    Box3 box;
    box.Add(position_);
    return box;
}

bool Vertex2d::HitTest(const Vec3& point, double tolerance) const {
    const double dx = point.x - position_.x;
    const double dy = point.y - position_.y;
    const double dz = point.z - position_.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz) <= tolerance;
}

std::vector<Grip> Vertex2d::Grips() const {
    return {Grip{0, position_, "vertex"}};
}

EditStatus Vertex2d::MoveGrip(std::uint32_t index, const Vec3& to) {
    if (index != 0) return EditStatus::Fail("Vertex2D 只有 0 一枚把子（vertex）");
    SetPosition(to);
    return EditStatus::Success();
}

EditStatus Vertex2d::Translate(const Vec3& delta) {
    SetPosition(Vec3{position_.x + delta.x, position_.y + delta.y, position_.z + delta.z});
    return EditStatus::Success();
}

std::string Vertex2d::Describe() const {
    std::ostringstream os;
    os << "Vertex2D h=0x" << std::hex << std::uppercase << HandleId() << std::dec << " ("
       << std::fixed << std::setprecision(4) << position_.x << ',' << position_.y << ')';
    return os.str();
}

std::vector<edit::PropertyRow> Polyline2d::CustomProperties() const {

    return {edit::BoolRow("几何", "closed", closed_ ? "1" : "0"),
            edit::NumberRow("几何", "startWidth", edit::FormatNumber(start_width_)),
            edit::NumberRow("几何", "endWidth", edit::FormatNumber(end_width_)),
            edit::NumberRow("几何", "elevation", edit::FormatNumber(elevation_)),
            edit::NumberRow("几何", "thickness", edit::FormatNumber(thickness_))};
}

EditStatus Polyline2d::Apply(const edit::EditCommand& command) {

    if (command.kind == edit::EditCommandKind::kSetScalar &&
        IsCommonScalarKey(command.key))
        return Entity::Apply(command);

    using K = edit::EditCommandKind;
    if (command.kind != K::kSetScalar) return Entity::Apply(command);
    if (command.key == "closed") {
        SetClosed(command.scalar != 0.0);
        return EditStatus::Success();
    }
    if (command.key == "startWidth") {
        if (command.scalar < 0.0) return EditStatus::Fail("起始宽不能为负");
        SetStartWidth(command.scalar);
        return EditStatus::Success();
    }
    if (command.key == "endWidth") {
        if (command.scalar < 0.0) return EditStatus::Fail("终止宽不能为负");
        SetEndWidth(command.scalar);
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
    return EditStatus::Fail("POLYLINE_2D 不认识数值键: " + command.key);
}

EditStatus Polyline2d::Transform(const Matrix2d& m) {

    const double scale = m.AverageScale();
    SetStartWidth(start_width_ * scale);
    SetEndWidth(end_width_ * scale);
    return EditStatus::Success();
}

}
