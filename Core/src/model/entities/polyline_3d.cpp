#include "dwg/core/model/entities/polyline_3d.hpp"

#include <cmath>
#include <iomanip>
#include <sstream>

namespace dwg::core {

Box3 Polyline3d::Bounds() const {
    return Box3{};
}

bool Polyline3d::HitTest(const Vec3& , double ) const {
    return false;
}

EditStatus Polyline3d::Translate(const Vec3& ) {

    return EditStatus::Fail("Polyline3D 的平移需联动顶点帧（句柄流面 M3 落地后开放）");
}

EditStatus Polyline3d::Apply(const edit::EditCommand& command) {

    if (command.kind != edit::EditCommandKind::kSetScalar) return Entity::Apply(command);
    if (command.key == "closed") {
        if (command.scalar != 0.0)
            SetFlag(static_cast<std::uint8_t>(flag_ | 0x01U));
        else
            SetFlag(static_cast<std::uint8_t>(flag_ & ~0x01U));
        MarkModelEdited();
        return EditStatus::Success();
    }
    if (command.key == "curveType") {
        const int ct = static_cast<int>(std::lround(command.scalar));
        if (!std::isfinite(command.scalar) || std::fabs(command.scalar - ct) > 1e-9 ||
            (ct != 0 && ct != 5 && ct != 6 && ct != 8)) {
            return EditStatus::Fail("拟合/平滑仅支持 0(无)/5(二次 B 样条)/6(三次 B 样条)/8(Bezier)");
        }
        SetCurveType(static_cast<std::uint8_t>(ct));
        MarkModelEdited();
        return EditStatus::Success();
    }
    return Entity::Apply(command);
}

std::vector<edit::PropertyRow> Polyline3d::CustomProperties() const {
    return {edit::NumberRow("几何", "flag", edit::FormatNumber(flag_)),
            edit::NumberRow("几何", "curveType", edit::FormatNumber(curve_type_)),
            edit::NumberRow("几何", "closed", (flag_ & 0x01U) ? "1" : "0")};
}

std::string Polyline3d::Describe() const {
    std::ostringstream os;
    os << "Polyline3D h=0x" << std::hex << std::uppercase << HandleId() << std::dec
       << " flag=" << static_cast<int>(flag_) << " curve=" << static_cast<int>(curve_type_);
    return os.str();
}

Box3 Vertex3d::Bounds() const {
    Box3 box;
    box.Add(position_);
    return box;
}

bool Vertex3d::HitTest(const Vec3& point, double tolerance) const {
    const double dx = point.x - position_.x;
    const double dy = point.y - position_.y;
    const double dz = point.z - position_.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz) <= tolerance;
}

std::vector<Grip> Vertex3d::Grips() const {
    return {Grip{0, position_, "vertex"}};
}

EditStatus Vertex3d::MoveGrip(std::uint32_t index, const Vec3& to) {
    if (index != 0) return EditStatus::Fail("Vertex3D 只有 0 一枚把子（vertex）");
    SetPosition(to);
    return EditStatus::Success();
}

EditStatus Vertex3d::Translate(const Vec3& delta) {
    SetPosition(Vec3{position_.x + delta.x, position_.y + delta.y, position_.z + delta.z});
    return EditStatus::Success();
}

EditStatus Vertex3d::Apply(const edit::EditCommand& command) {

    if (command.kind != edit::EditCommandKind::kSetScalar) return Entity::Apply(command);
    const bool is_x = command.key == "x";
    const bool is_y = command.key == "y";
    const bool is_z = command.key == "z";
    if (!is_x && !is_y && !is_z) return Entity::Apply(command);
    if (!std::isfinite(command.scalar))
        return EditStatus::Fail("顶点坐标必须有限");
    Vec3 p = position_;
    if (is_x) p.x = command.scalar;
    else if (is_y) p.y = command.scalar;
    else p.z = command.scalar;
    SetPosition(p);
    return EditStatus::Success();
}

std::vector<edit::PropertyRow> Vertex3d::CustomProperties() const {
    return {edit::NumberRow("几何", "x", edit::FormatNumber(position_.x)),
            edit::NumberRow("几何", "y", edit::FormatNumber(position_.y)),
            edit::NumberRow("几何", "z", edit::FormatNumber(position_.z)),
            edit::NumberRow("几何", "flag", edit::FormatNumber(flag_))};
}

std::string Vertex3d::Describe() const {
    std::ostringstream os;
    os << "Vertex3D h=0x" << std::hex << std::uppercase << HandleId() << std::dec << " ("
       << std::fixed << std::setprecision(4) << position_.x << ',' << position_.y << ','
       << position_.z << ')';
    return os.str();
}

}
