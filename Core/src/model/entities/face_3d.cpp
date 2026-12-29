#include "dwg/core/model/entities/face_3d.hpp"

#include <cmath>
#include <iomanip>
#include <sstream>

#include "dwg/core/model/geometry.hpp"

namespace dwg::core {

Box3 Face3d::Bounds() const {
    Box3 box;
    for (const auto& c : corners_) box.Add(c);
    return box;
}

bool Face3d::HitTest(const Vec3& point, double tolerance) const {

    if (!(tolerance >= 0.0) || !std::isfinite(tolerance)) return false;
    for (int i = 0; i < 4; ++i) {
        const Vec3& a = corners_[i];
        const Vec3& b = corners_[(i + 1) % 4];
        if (std::abs(point.z - a.z) > tolerance) continue;
        if (DistancePointToSegment(point.Xy(), a.Xy(), b.Xy()) <= tolerance) return true;
    }
    return false;
}

std::vector<Grip> Face3d::Grips() const {
    std::vector<Grip> grips;
    grips.reserve(4);
    for (int i = 0; i < 4; ++i) {
        grips.push_back(Grip{static_cast<std::uint32_t>(i), corners_[i],
                             "corner[" + std::to_string(i) + "]"});
    }
    return grips;
}

EditStatus Face3d::MoveGrip(std::uint32_t index, const Vec3& to) {
    if (index >= 4) return EditStatus::Fail("Face3d 只有 0..3 四枚角点把子");
    corners_[index] = to;
    MarkModelEdited();
    return EditStatus::Success();
}

EditStatus Face3d::Translate(const Vec3& delta) {
    for (auto& c : corners_) {
        c.x += delta.x;
        c.y += delta.y;
        c.z += delta.z;
    }
    MarkModelEdited();
    return EditStatus::Success();
}

std::string Face3d::Describe() const {
    std::ostringstream os;
    os << "Face3d h=0x" << std::hex << std::uppercase << HandleId() << std::dec << " ("
       << std::fixed << std::setprecision(4) << corners_[0].x << ',' << corners_[0].y << ')';
    return os.str();
}

std::vector<edit::PropertyRow> Face3d::CustomProperties() const {

    return {edit::EnumRow("几何", "invisFlags", std::to_string(invis_flags_), false),
            edit::BoolRow("几何", "cornerZIsZero", corner_z_is_zero_ ? "是" : "否", true)};
}

EditStatus Face3d::Apply(const edit::EditCommand& command) {

    if (command.kind == edit::EditCommandKind::kSetScalar &&
        IsCommonScalarKey(command.key))
        return Entity::Apply(command);

    using K = edit::EditCommandKind;
    if (command.kind != K::kSetScalar) return Entity::Apply(command);
    if (command.key == "invisFlags") {

        if (command.scalar < 0.0 || command.scalar > 15.0)
            return EditStatus::Fail("不可见边标志必须在 0..15");
        SetInvisFlags(static_cast<std::int16_t>(command.scalar));

        SetInvisFlagsAbsent(false);
        return EditStatus::Success();
    }
    if (command.key == "edge1" || command.key == "edge2" ||
        command.key == "edge3" || command.key == "edge4") {

        if (command.scalar != 0.0 && command.scalar != 1.0) {
            return EditStatus::Fail("3DFACE 边可见性只接受 可见/不可见（1/0）");
        }
        const int bit = command.key.back() - '1';
        std::uint16_t flags = static_cast<std::uint16_t>(invis_flags_) & 0x0Fu;
        if (command.scalar != 0.0) {
            flags = static_cast<std::uint16_t>(flags & ~(1u << bit));
        } else {
            flags = static_cast<std::uint16_t>(flags | (1u << bit));
        }
        SetInvisFlags(static_cast<std::int16_t>(flags));
        SetInvisFlagsAbsent(false);
        MarkModelEdited();
        return EditStatus::Success();
    }
    if (command.key == "vertex.x" || command.key == "vertex.y" ||
        command.key == "vertex.z") {

        if (!std::isfinite(command.scalar)) {
            return EditStatus::Fail("3DFACE 顶点坐标非有限");
        }
        if (command.key == "vertex.x") {
            corners_[0].x = command.scalar;
        } else if (command.key == "vertex.y") {
            corners_[0].y = command.scalar;
        } else {
            corners_[0].z = command.scalar;

            if (corners_[0].z != 0.0) SetCornerZIsZero(false);
        }
        MarkModelEdited();
        return EditStatus::Success();
    }
    return EditStatus::Fail("3DFACE 不认识数值键: " + command.key);
}

EditStatus Face3d::Transform(const Matrix2d& m) {

    std::array<Vec3, 4> cs{};
    for (std::size_t i = 0; i < corners_.size(); ++i) cs[i] = m.Apply(corners_[i]);
    SetCorners(cs);
    return EditStatus::Success();
}

}
