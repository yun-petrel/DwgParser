#include "dwg/core/model/entities/leader.hpp"

#include <cmath>
#include <iomanip>
#include <sstream>

#include "dwg/core/model/geometry.hpp"

namespace dwg::core {
namespace {

double PointSegmentDistance3d(const Vec3& p, const Vec3& a, const Vec3& b) {
    const double abx = b.x - a.x;
    const double aby = b.y - a.y;
    const double abz = b.z - a.z;
    const double apx = p.x - a.x;
    const double apy = p.y - a.y;
    const double apz = p.z - a.z;
    const double len2 = abx * abx + aby * aby + abz * abz;
    double t = 0.0;
    if (len2 > 0.0) {
        t = (apx * abx + apy * aby + apz * abz) / len2;
        if (t < 0.0) t = 0.0;
        else if (t > 1.0) t = 1.0;
    }
    const double dx = apx - abx * t;
    const double dy = apy - aby * t;
    const double dz = apz - abz * t;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

}

Box3 Leader::Bounds() const {
    Box3 box;
    for (const auto& p : points_) box.Add(p);
    return box;
}

bool Leader::HitTest(const Vec3& point, double tolerance) const {

    if (!(tolerance >= 0.0) || !std::isfinite(tolerance)) return false;
    if (points_.empty()) return false;
    if (points_.size() == 1) {
        const double dx = point.x - points_[0].x;
        const double dy = point.y - points_[0].y;
        const double dz = point.z - points_[0].z;
        return std::sqrt(dx * dx + dy * dy + dz * dz) <= tolerance;
    }
    for (std::size_t i = 0; i + 1 < points_.size(); ++i) {
        if (PointSegmentDistance3d(point, points_[i], points_[i + 1]) <= tolerance) return true;
    }
    return false;
}

std::vector<Grip> Leader::Grips() const {
    std::vector<Grip> grips;
    grips.reserve(points_.size());
    for (std::size_t i = 0; i < points_.size(); ++i) {
        grips.push_back(Grip{static_cast<std::uint32_t>(i), points_[i],
                             "vertex[" + std::to_string(i) + "]"});
    }
    return grips;
}

EditStatus Leader::MoveGrip(std::uint32_t index, const Vec3& to) {
    if (index >= points_.size()) {
        return EditStatus::Fail("Leader 把子序号越界（共 " + std::to_string(points_.size()) +
                                " 枚顶点）");
    }
    points_[index] = to;
    MarkModelEdited();
    return EditStatus::Success();
}

EditStatus Leader::Translate(const Vec3& delta) {
    for (auto& p : points_) {
        p.x += delta.x;
        p.y += delta.y;
        p.z += delta.z;
    }
    MarkModelEdited();
    return EditStatus::Success();
}

std::string Leader::Describe() const {
    std::ostringstream os;
    os << "Leader h=0x" << std::hex << std::uppercase << HandleId() << std::dec << " "
       << points_.size() << " 顶点";
    return os.str();
}

std::vector<edit::PropertyRow> Leader::CustomProperties() const {
    return {edit::NumberRow("几何", "vertexCount", std::to_string(points_.size()), true),
            edit::EnumRow("引线", "annotType", std::to_string(annot_type_)),
            edit::EnumRow("引线", "pathType", std::to_string(path_type_)),
            edit::BoolRow("引线", "arrowheadOn", arrowhead_on_ ? "1" : "0"),
            edit::EnumRow("引线", "arrowheadType", std::to_string(arrowhead_type_)),
            edit::NumberRow("引线", "boxHeight", edit::FormatNumber(box_height_)),
            edit::NumberRow("引线", "boxWidth", edit::FormatNumber(box_width_))};
}

EditStatus Leader::Apply(const edit::EditCommand& command) {

    if (command.kind == edit::EditCommandKind::kSetScalar &&
        IsCommonScalarKey(command.key))
        return Entity::Apply(command);

    using K = edit::EditCommandKind;
    if (command.kind != K::kSetScalar) return Entity::Apply(command);
    if (command.key == "annotType") {
        SetAnnotType(static_cast<std::int16_t>(command.scalar));
        return EditStatus::Success();
    }
    if (command.key == "pathType") {
        SetPathType(static_cast<std::int16_t>(command.scalar));
        return EditStatus::Success();
    }
    if (command.key == "arrowheadOn") {
        SetArrowheadOn(command.scalar != 0.0);
        return EditStatus::Success();
    }
    if (command.key == "arrowheadType") {
        SetArrowheadType(static_cast<std::int16_t>(command.scalar));
        return EditStatus::Success();
    }
    if (command.key == "boxHeight") {
        if (command.scalar < 0.0) return EditStatus::Fail("注文框高不能为负");
        SetBoxHeight(command.scalar);
        return EditStatus::Success();
    }
    if (command.key == "boxWidth") {
        if (command.scalar < 0.0) return EditStatus::Fail("注文框宽不能为负");
        SetBoxWidth(command.scalar);
        return EditStatus::Success();
    }
    return EditStatus::Fail("LEADER 不认识数值键: " + command.key);
}

EditStatus Leader::Transform(const Matrix2d& m) {

    std::vector<Vec3> pts;
    pts.reserve(points_.size());
    for (const auto& p : points_) pts.push_back(m.Apply(p));
    SetPoints(std::move(pts));
    SetOrigin(m.Apply(origin_));
    SetInsertionOffset(m.Apply(insertion_offset_));
    SetEndPointProjection(m.Apply(end_pt_projection_));

    SetExtrusion(m.ApplyVector(extrusion_));
    SetXDirection(m.ApplyVector(x_direction_));

    const double scale = m.AverageScale();
    SetBoxHeight(box_height_ * scale);
    SetBoxWidth(box_width_ * scale);
    return EditStatus::Success();
}

}
