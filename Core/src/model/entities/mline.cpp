#include "dwg/core/model/entities/mline.hpp"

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

std::vector<Vec2> MLine::Centerline() const {
    std::vector<Vec2> out;
    out.reserve(vertices_.size());
    for (const auto& v : vertices_) out.push_back(Vec2{v.position.x, v.position.y});
    return out;
}

Box3 MLine::Bounds() const {
    Box3 box;
    for (const auto& v : vertices_) box.Add(v.position);
    return box;
}

bool MLine::HitTest(const Vec3& point, double tolerance) const {

    if (!(tolerance >= 0.0) || !std::isfinite(tolerance)) return false;
    if (vertices_.empty()) return false;
    if (vertices_.size() == 1) {
        const double dx = point.x - vertices_[0].position.x;
        const double dy = point.y - vertices_[0].position.y;
        const double dz = point.z - vertices_[0].position.z;
        return std::sqrt(dx * dx + dy * dy + dz * dz) <= tolerance;
    }
    for (std::size_t i = 0; i + 1 < vertices_.size(); ++i) {
        if (PointSegmentDistance3d(point, vertices_[i].position, vertices_[i + 1].position) <=
            tolerance)
            return true;
    }
    return false;
}

std::vector<Grip> MLine::Grips() const {
    std::vector<Grip> grips;
    grips.reserve(vertices_.size());
    for (std::size_t i = 0; i < vertices_.size(); ++i) {
        grips.push_back(Grip{static_cast<std::uint32_t>(i), vertices_[i].position,
                             "vertex[" + std::to_string(i) + "]"});
    }
    return grips;
}

EditStatus MLine::MoveGrip(std::uint32_t index, const Vec3& to) {
    if (index >= vertices_.size()) {
        return EditStatus::Fail("MLine 把子序号越界（共 " + std::to_string(vertices_.size()) +
                               " 枚顶点）");
    }
    vertices_[index].position = to;
    MarkModelEdited();
    return EditStatus::Success();
}

EditStatus MLine::Translate(const Vec3& delta) {
    for (auto& v : vertices_) {
        v.position.x += delta.x;
        v.position.y += delta.y;
        v.position.z += delta.z;

    }
    base_point_.x += delta.x;
    base_point_.y += delta.y;
    elevation_ += delta.z;
    MarkModelEdited();
    return EditStatus::Success();
}

std::string MLine::Describe() const {
    std::ostringstream os;
    os << "MLine h=0x" << std::hex << std::uppercase << HandleId() << std::dec << ' '
       << vertices_.size() << " 顶点 × " << line_count_ << " 平行线 scale=" << std::fixed
       << std::setprecision(3) << scale_;
    return os.str();
}

std::vector<edit::PropertyRow> MLine::CustomProperties() const {
    return {edit::NumberRow("多线", "scale", edit::FormatNumber(scale_)),
            edit::EnumRowWith("多线", "justification", std::to_string(justification_),
                              {edit::Choice(0, "上"), edit::Choice(1, "无偏移"),
                               edit::Choice(2, "下")}),
            edit::EnumRow("多线", "flags", std::to_string(flags_), true),
            edit::NumberRow("多线", "lineCount", std::to_string(line_count_), true),
            edit::NumberRow("多线", "vertexCount", std::to_string(vertices_.size()), true),
            edit::NumberRow("多线", "elevation", edit::FormatNumber(elevation_))};
}

EditStatus MLine::Apply(const edit::EditCommand& command) {

    if (command.kind == edit::EditCommandKind::kSetScalar &&
        IsCommonScalarKey(command.key))
        return Entity::Apply(command);

    using K = edit::EditCommandKind;
    if (command.kind != K::kSetScalar) return Entity::Apply(command);
    if (command.key == "scale") {

        if (!(command.scalar > 0.0)) return EditStatus::Fail("多线缩放必须为正");
        SetScale(command.scalar);
        return EditStatus::Success();
    }
    if (command.key == "justification") {

        if (command.scalar < 0.0 || command.scalar > 2.0)
            return EditStatus::Fail("对齐方式必须在 0..2");
        SetJustification(static_cast<std::int16_t>(command.scalar));
        return EditStatus::Success();
    }
    if (command.key == "elevation") { SetElevation(command.scalar); return EditStatus::Success(); }
    return EditStatus::Fail("MLINE 不认识数值键: " + command.key);
}

EditStatus MLine::Transform(const Matrix2d& m) {

    for (auto& v : vertices_) {
        v.position = m.Apply(v.position);
        const Vec3 dir = m.ApplyVector(v.direction);
        const Vec3 mit = m.ApplyVector(v.miter);
        const double dir_len = std::hypot(dir.x, dir.y);
        const double mit_len = std::hypot(mit.x, mit.y);
        if (dir_len > 0.0) v.direction = Vec3{dir.x / dir_len, dir.y / dir_len, dir.z};
        if (mit_len > 0.0) v.miter = Vec3{mit.x / mit_len, mit.y / mit_len, mit.z};
    }
    SetBasePoint(m.Apply(Vec2{base_point_.x, base_point_.y}));

    const double scale = m.AverageScale();
    if (scale > 0.0) SetScale(scale_ * scale);
    return EditStatus::Success();
}

}
