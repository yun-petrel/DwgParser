#include "dwg/core/model/entities/line.hpp"

#include <cmath>
#include <iomanip>
#include <sstream>

namespace dwg::core {
namespace {

std::string FormatPoint(const Vec3& p) {
    std::ostringstream os;
    os << std::fixed << std::setprecision(4) << p.x << ',' << p.y;
    return os.str();
}

}

Box3 Line::Bounds() const {
    Box3 box;
    box.Add(start_).Add(end_);
    return box;
}

bool Line::HitTest(const Vec3& point, double tolerance) const {

    if (!(tolerance >= 0.0) || !std::isfinite(tolerance)) return false;

    if (std::abs(point.z - start_.z) > tolerance) return false;
    const double d = DistancePointToSegment(point.Xy(), start_.Xy(), end_.Xy());
    return d <= tolerance;
}

std::vector<Grip> Line::Grips() const {

    return {Grip{0, start_, "start"},
            Grip{1, end_, "end"},
            Grip{2, Vec3{(start_.x + end_.x) * 0.5, (start_.y + end_.y) * 0.5,
                         (start_.z + end_.z) * 0.5},
                 "midpoint"}};
}

EditStatus Line::MoveGrip(std::uint32_t index, const Vec3& to) {
    switch (index) {
        case 0:
            SetStart(to);
            return EditStatus::Success();
        case 1:
            SetEnd(to);
            return EditStatus::Success();
        case 2: {

            const double mx = (start_.x + end_.x) * 0.5;
            const double my = (start_.y + end_.y) * 0.5;
            const double mz = (start_.z + end_.z) * 0.5;
            const double dx = to.x - mx;
            const double dy = to.y - my;
            const double dz = to.z - mz;
            SetEndpoints(Vec3{start_.x + dx, start_.y + dy, start_.z + dz},
                         Vec3{end_.x + dx, end_.y + dy, end_.z + dz});
            return EditStatus::Success();
        }
        default:
            return EditStatus::Fail("Line 只有 0-2 三枚把子（start/end/midpoint）");
    }
}

EditStatus Line::Translate(const Vec3& delta) {

    SetEndpoints(Vec3{start_.x + delta.x, start_.y + delta.y, start_.z + delta.z},
                 Vec3{end_.x + delta.x, end_.y + delta.y, end_.z + delta.z});
    return EditStatus::Success();
}

std::string Line::Describe() const {
    std::ostringstream os;
    os << "Line h=0x" << std::hex << std::uppercase << HandleId() << std::dec << " ("
       << FormatPoint(start_) << ")->(" << FormatPoint(end_) << ')';
    return os.str();
}

double Line::Length() const noexcept {
    const double dx = end_.x - start_.x;
    const double dy = end_.y - start_.y;
    const double dz = end_.z - start_.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

double Line::AngleRadians() const noexcept {

    return std::atan2(end_.y - start_.y, end_.x - start_.x);
}

std::vector<edit::PropertyRow> Line::CustomProperties() const {
    const auto pt = [](const Vec3& v) {
        return "(" + std::to_string(v.x) + ", " + std::to_string(v.y) + ", " +
               std::to_string(v.z) + ")";
    };

    return {edit::NumberRow("几何", "start", pt(start_), true),
            edit::NumberRow("几何", "end", pt(end_), true),
            edit::NumberRow("几何", "start.x", edit::FormatNumber(start_.x)),
            edit::NumberRow("几何", "start.y", edit::FormatNumber(start_.y)),
            edit::NumberRow("几何", "start.z", edit::FormatNumber(start_.z)),
            edit::NumberRow("几何", "end.x", edit::FormatNumber(end_.x)),
            edit::NumberRow("几何", "end.y", edit::FormatNumber(end_.y)),
            edit::NumberRow("几何", "end.z", edit::FormatNumber(end_.z)),

            edit::DerivedRow("几何", "length", Length()),
            edit::AngleRow("几何", "angle", AngleRadians(), true),
            edit::NumberRow("几何", "thickness", edit::FormatNumber(thickness_))};
}

EditStatus Line::Apply(const edit::EditCommand& command) {

    if (command.kind == edit::EditCommandKind::kSetScalar &&
        IsCommonScalarKey(command.key))
        return Entity::Apply(command);

    if (command.kind == edit::EditCommandKind::kSetScalar) {

        if (command.key == "start.x" || command.key == "start.y" || command.key == "start.z") {
            Vec3 p = start_;
            if (command.key == "start.x") p.x = command.scalar;
            if (command.key == "start.y") p.y = command.scalar;
            if (command.key == "start.z") p.z = command.scalar;
            SetStart(p);
            return EditStatus::Success();
        }
        if (command.key == "end.x" || command.key == "end.y" || command.key == "end.z") {
            Vec3 p = end_;
            if (command.key == "end.x") p.x = command.scalar;
            if (command.key == "end.y") p.y = command.scalar;
            if (command.key == "end.z") p.z = command.scalar;
            SetEnd(p);
            return EditStatus::Success();
        }
        if (command.key == "thickness") {
            SetThickness(command.scalar);
            return EditStatus::Success();
        }
        return EditStatus::Fail("LINE 不认识数值键: " + command.key);
    }
    return Entity::Apply(command);
}

EditStatus Line::Transform(const Matrix2d& m) {

    SetEndpoints(m.Apply(start_), m.Apply(end_));
    SetExtrusion(m.ApplyVector(extrusion_));
    return EditStatus::Success();
}

}
