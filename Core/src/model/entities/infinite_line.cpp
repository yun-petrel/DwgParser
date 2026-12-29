#include "dwg/core/model/entities/infinite_line.hpp"

#include <cmath>
#include <iomanip>
#include <sstream>

namespace dwg::core {

Box3 InfiniteLineBase::Bounds() const {
    return Box3{};
}

EditStatus InfiniteLineBase::Translate(const Vec3& delta) {
    SetPoint(Vec3{point_.x + delta.x, point_.y + delta.y, point_.z + delta.z});
    return EditStatus::Success();
}

namespace {

double DistanceToLine(const Vec2& p, const Vec2& a, const Vec2& dir, bool half_only) {
    const double len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
    if (len <= 0.0) {
        const double dx = p.x - a.x;
        const double dy = p.y - a.y;
        return std::sqrt(dx * dx + dy * dy);
    }
    const double ux = dir.x / len;
    const double uy = dir.y / len;
    const double t = (p.x - a.x) * ux + (p.y - a.y) * uy;
    if (half_only && t < 0.0) {

        const double dx = p.x - a.x;
        const double dy = p.y - a.y;
        return std::sqrt(dx * dx + dy * dy);
    }

    const double cx = a.x + t * ux;
    const double cy = a.y + t * uy;
    const double dx = p.x - cx;
    const double dy = p.y - cy;
    return std::sqrt(dx * dx + dy * dy);
}

}

bool Ray::HitTest(const Vec3& point, double tolerance) const {

    if (!(tolerance >= 0.0) || !std::isfinite(tolerance)) return false;
    if (std::abs(point.z - point_.z) > tolerance) return false;
    return DistanceToLine(point.Xy(), point_.Xy(), direction_.Xy(), true) <=
           tolerance;
}

std::vector<Grip> Ray::Grips() const {
    return {Grip{0, point_, "point"}};
}

EditStatus Ray::MoveGrip(std::uint32_t index, const Vec3& to) {
    if (index != 0) return EditStatus::Fail("Ray 只有 0 一枚把子（point）");
    SetPoint(to);
    return EditStatus::Success();
}

std::string Ray::Describe() const {
    std::ostringstream os;
    os << "Ray h=0x" << std::hex << std::uppercase << HandleId() << std::dec << " ("
       << std::fixed << std::setprecision(4) << point_.x << ',' << point_.y << ')';
    return os.str();
}

bool XLine::HitTest(const Vec3& point, double tolerance) const {

    if (!(tolerance >= 0.0) || !std::isfinite(tolerance)) return false;
    if (std::abs(point.z - point_.z) > tolerance) return false;
    return DistanceToLine(point.Xy(), point_.Xy(), direction_.Xy(), false) <=
           tolerance;
}

std::vector<Grip> XLine::Grips() const {
    return {Grip{0, point_, "point"}};
}

EditStatus XLine::MoveGrip(std::uint32_t index, const Vec3& to) {
    if (index != 0) return EditStatus::Fail("XLine 只有 0 一枚把子（point）");
    SetPoint(to);
    return EditStatus::Success();
}

std::string XLine::Describe() const {
    std::ostringstream os;
    os << "XLine h=0x" << std::hex << std::uppercase << HandleId() << std::dec << " ("
       << std::fixed << std::setprecision(4) << point_.x << ',' << point_.y << ')';
    return os.str();
}

std::vector<edit::PropertyRow> InfiniteLineBase::CustomProperties() const {

    return {edit::NumberRow("几何", "point", "(" + edit::FormatNumber(point_.x) + ", " +
                                    edit::FormatNumber(point_.y) + ", " +
                                    edit::FormatNumber(point_.z) + ")", true),
            edit::NumberRow("几何", "direction", "(" + edit::FormatNumber(direction_.x) + ", " +
                                        edit::FormatNumber(direction_.y) + ", " +
                                        edit::FormatNumber(direction_.z) + ")", true)};
}

EditStatus InfiniteLineBase::Apply(const edit::EditCommand& command) {

    if (command.kind == edit::EditCommandKind::kSetScalar &&
        IsCommonScalarKey(command.key))
        return Entity::Apply(command);

    if (command.kind == edit::EditCommandKind::kSetScalar && std::isfinite(command.scalar)) {

        if (command.key == "base.x" || command.key == "base.y" || command.key == "base.z") {
            Vec3 p = point_;
            if (command.key == "base.x") p.x = command.scalar;
            if (command.key == "base.y") p.y = command.scalar;
            if (command.key == "base.z") p.z = command.scalar;
            SetPoint(p);
            return EditStatus::Success();
        }
        if (command.key == "second.x" || command.key == "second.y" ||
            command.key == "second.z") {
            const double len = std::sqrt(direction_.x * direction_.x +
                                         direction_.y * direction_.y +
                                         direction_.z * direction_.z);
            if (!(len > 1e-12) || !std::isfinite(len))
                return EditStatus::Fail("无限线方向无效，无法定位第二点");
            Vec3 second{point_.x + direction_.x / len, point_.y + direction_.y / len,
                        point_.z + direction_.z / len};
            if (command.key == "second.x") second.x = command.scalar;
            if (command.key == "second.y") second.y = command.scalar;
            if (command.key == "second.z") second.z = command.scalar;
            const Vec3 raw{second.x - point_.x, second.y - point_.y, second.z - point_.z};
            const double rlen = std::sqrt(raw.x * raw.x + raw.y * raw.y + raw.z * raw.z);
            if (!(rlen > 1e-12) || !std::isfinite(rlen))
                return EditStatus::Fail("第二点与基点重合，方向未定义");
            SetDirection(Vec3{raw.x / rlen, raw.y / rlen, raw.z / rlen});
            return EditStatus::Success();
        }
        if (command.key == "dir.x" || command.key == "dir.y" || command.key == "dir.z")
            return EditStatus::Fail("方向矢量为只读派生项: " + command.key);
    }

    return Entity::Apply(command);
}

EditStatus InfiniteLineBase::Transform(const Matrix2d& m) {

    SetPoint(m.Apply(point_));
    SetDirection(m.ApplyVector(direction_));
    return EditStatus::Success();
}

}
