#include "dwg/core/model/entities/solid.hpp"

#include <cmath>
#include <iomanip>
#include <sstream>

namespace dwg::core {
namespace {

[[nodiscard]] bool PointInQuadring(const Vec2& p, const std::array<Vec2, 4>& v) noexcept {
    bool inside = false;
    for (std::size_t i = 0, j = 3; i < 4; j = i++) {
        const Vec2& a = v[i];
        const Vec2& b = v[j];
        if ((a.y > p.y) != (b.y > p.y)) {
            const double t = (p.y - a.y) / (b.y - a.y);
            if (p.x < a.x + t * (b.x - a.x)) inside = !inside;
        }
    }
    return inside;
}

[[nodiscard]] std::array<Vec2, 4> VisualRing(const std::array<Vec2, 4>& corners) noexcept {
    std::array<Vec2, 4> v = corners;
    constexpr double kDupEps2 = 1e-12;
    for (std::size_t i = 0; i < 4; ++i) {
        for (std::size_t j = i + 1; j < 4; ++j) {
            const double dx = v[i].x - v[j].x;
            const double dy = v[i].y - v[j].y;
            if (dx * dx + dy * dy <= kDupEps2) return v;
        }
    }
    const double e01x = v[1].x - v[0].x, e01y = v[1].y - v[0].y;
    const double e12x = v[2].x - v[1].x, e12y = v[2].y - v[1].y;
    const double e23x = v[3].x - v[2].x, e23y = v[3].y - v[2].y;
    const double c1 = e01x * e12y - e01y * e12x;
    const double c2 = e12x * e23y - e12y * e23x;
    if ((c1 > 1e-12 && c2 < -1e-12) || (c1 < -1e-12 && c2 > 1e-12)) {
        std::swap(v[2], v[3]);
    }
    return v;
}

}

Box3 SolidBase::Bounds() const {
    Box3 box;
    for (const auto& c : corners_) box.Add(Vec3{c.x, c.y, elevation_});
    return box;
}

bool SolidBase::HitTest(const Vec3& point, double tolerance) const {

    if (!(tolerance >= 0.0) || !std::isfinite(tolerance)) return false;
    if (std::abs(point.z - elevation_) > tolerance) return false;
    const Vec2 p = point.Xy();
    const std::array<Vec2, 4> ring = VisualRing(corners_);
    if (PointInQuadring(p, ring)) return true;
    for (std::size_t i = 0; i < 4; ++i) {
        if (DistancePointToSegment(p, ring[i], ring[(i + 1) % 4]) <= tolerance) return true;
    }
    return false;
}

std::vector<Grip> SolidBase::Grips() const {
    std::vector<Grip> grips;
    grips.reserve(4);
    for (int i = 0; i < 4; ++i) {
        grips.push_back(Grip{static_cast<std::uint32_t>(i),
                             Vec3{corners_[i].x, corners_[i].y, elevation_},
                             "corner[" + std::to_string(i) + "]"});
    }
    return grips;
}

EditStatus SolidBase::MoveGrip(std::uint32_t index, const Vec3& to) {
    if (index >= 4) return EditStatus::Fail("Solid/Trace 只有 0..3 四枚角点把子");
    corners_[index] = Vec2{to.x, to.y};
    MarkModelEdited();
    return EditStatus::Success();
}

EditStatus SolidBase::Translate(const Vec3& delta) {
    for (auto& c : corners_) {
        c.x += delta.x;
        c.y += delta.y;
    }
    elevation_ += delta.z;
    MarkModelEdited();
    return EditStatus::Success();
}

std::string Solid::Describe() const {
    std::ostringstream os;
    os << "Solid h=0x" << std::hex << std::uppercase << HandleId() << std::dec << " 4 角";
    return os.str();
}

std::string Trace::Describe() const {
    std::ostringstream os;
    os << "Trace h=0x" << std::hex << std::uppercase << HandleId() << std::dec << " 4 角";
    return os.str();
}

std::vector<edit::PropertyRow> SolidBase::CustomProperties() const {

    return {edit::NumberRow("几何", "elevation", edit::FormatNumber(elevation_)),
            edit::NumberRow("几何", "thickness", edit::FormatNumber(thickness_))};
}

EditStatus SolidBase::Apply(const edit::EditCommand& command) {

    if (command.kind == edit::EditCommandKind::kSetScalar &&
        IsCommonScalarKey(command.key))
        return Entity::Apply(command);

    using K = edit::EditCommandKind;
    if (command.kind != K::kSetScalar) return Entity::Apply(command);
    if (command.key == "elevation") {
        SetElevation(command.scalar);
        return EditStatus::Success();
    }
    if (command.key == "thickness") {
        SetThickness(command.scalar);
        return EditStatus::Success();
    }
    if (command.key == "vertex.x" || command.key == "vertex.y") {

        if (!std::isfinite(command.scalar)) {
            return EditStatus::Fail("SOLID 顶点坐标非有限");
        }
        if (command.key == "vertex.x") {
            corners_[0].x = command.scalar;
        } else {
            corners_[0].y = command.scalar;
        }
        MarkModelEdited();
        return EditStatus::Success();
    }
    if (command.key.size() == 9 && command.key.rfind("corner", 0) == 0 &&
        command.key[6] >= '0' && command.key[6] <= '3' && command.key[7] == '.' &&
        (command.key[8] == 'x' || command.key[8] == 'y')) {

        if (!std::isfinite(command.scalar)) {
            return EditStatus::Fail("SOLID 角点坐标非有限");
        }
        const std::size_t corner = static_cast<std::size_t>(command.key[6] - '0');
        if (command.key[8] == 'x') corners_[corner].x = command.scalar;
        else corners_[corner].y = command.scalar;
        MarkModelEdited();
        return EditStatus::Success();
    }
    return EditStatus::Fail("SOLID/TRACE 不认识数值键: " + command.key);
}

EditStatus SolidBase::Transform(const Matrix2d& m) {

    std::array<Vec2, 4> cs{};
    for (std::size_t i = 0; i < corners_.size(); ++i) cs[i] = m.Apply(corners_[i]);
    SetCorners(cs);
    SetExtrusion(m.ApplyVector(extrusion_));
    return EditStatus::Success();
}

}
