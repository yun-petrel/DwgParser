#include "dwg/core/model/entities/dimension.hpp"

#include <cmath>
#include <iomanip>
#include <sstream>

namespace dwg::core {
namespace {

std::string Hex(EntityHandle h) {
    std::ostringstream os;
    os << std::hex << std::uppercase << h;
    return os.str();
}

std::string FormatPoint(const Vec2& p) {
    std::ostringstream os;
    os << std::fixed << std::setprecision(4) << p.x << ',' << p.y;
    return os.str();
}

}

std::string_view DimSubtypeName(DimSubtype s) noexcept {
    switch (s) {
        case DimSubtype::kLinear: return "linear";
        case DimSubtype::kAligned: return "aligned";
        case DimSubtype::kRadius: return "radius";
        case DimSubtype::kDiameter: return "diameter";
        case DimSubtype::kAng3pt: return "ang3pt";
        case DimSubtype::kAng2ln: return "ang2ln";
        case DimSubtype::kOrdinate: return "ordinate";
    }
    return "linear";
}

Box3 DimensionBase::GeometryBounds() const {

    Box3 box;
    for (const auto& p : points_) box.Add(p);
    if (!points_.empty()) box.Add(Vec3{text_mid.x, text_mid.y, elevation_});
    return box;
}

Box3 DimensionBase::Bounds() const { return GeometryBounds(); }

bool DimensionBase::HitTest(const Vec3& point, double tolerance) const {

    if (!(tolerance >= 0.0) || !std::isfinite(tolerance)) return false;

    if (std::abs(point.z - elevation_) > tolerance) return false;

    if (points_.empty()) return false;
    if (points_.size() == 1) {
        const auto& p = points_.front();
        return std::hypot(point.x - p.x, point.y - p.y) <= tolerance;
    }
    for (std::size_t i = 0; i + 1 < points_.size(); ++i) {
        if (DistancePointToSegment(Vec2{point.x, point.y},
                                   Vec2{points_[i].x, points_[i].y},
                                   Vec2{points_[i + 1].x, points_[i + 1].y}) <= tolerance) {
            return true;
        }
    }
    return false;
}

EditStatus DimensionBase::Translate(const Vec3& delta) {
    for (auto& p : points_) {
        p.x += delta.x;
        p.y += delta.y;
        p.z += delta.z;
    }
    text_mid.x += delta.x;
    text_mid.y += delta.y;
    MarkModelEdited();
    return EditStatus::Success();
}

std::string DimensionBase::Describe() const {
    std::ostringstream os;
    os << "Dimension[" << DimSubtypeName(subtype_) << "] h=0x" << Hex(HandleId())
       << " pts=" << points_.size() << " textMid=(" << FormatPoint(text_mid)
       << ") meas=" << measurement_;
    if (!user_text_.empty()) os << " userText=\"" << user_text_ << '"';
    return os.str();
}

std::vector<edit::PropertyRow> DimensionBase::CustomProperties() const {

    return {edit::EnumRow("标注", "subtype", std::to_string(static_cast<int>(subtype_)), true),
            edit::NumberRow("标注", "measurement", edit::FormatNumber(measurement_), true),
            edit::TextRow("标注", "userText", user_text_, false),
            edit::AngleRow("标注", "textRotation", text_rotation_),
            edit::EnumRow("标注", "textFlags", std::to_string(text_flags_)),
            edit::EnumRow("标注", "attachment", std::to_string(attachment_)),
            edit::NumberRow("标注", "elevation", edit::FormatNumber(elevation_))};
}

EditStatus DimensionBase::Apply(const edit::EditCommand& command) {

    if (command.kind == edit::EditCommandKind::kSetScalar &&
        IsCommonScalarKey(command.key))
        return Entity::Apply(command);

    using K = edit::EditCommandKind;
    if (command.kind == K::kSetText) {
        if (command.key != "userText")
            return EditStatus::Fail("DIMENSION 不认识文本键: " + command.key);

        SetUserText(command.text);
        return EditStatus::Success();
    }
    if (command.kind != K::kSetScalar) return Entity::Apply(command);
    if (command.key == "textRotation") { SetTextRotation(command.scalar); return EditStatus::Success(); }
    if (command.key == "textFlags") {
        if (command.scalar < 0.0 || command.scalar > 255.0)
            return EditStatus::Fail("文字标志必须在 0..255");
        SetTextFlags(static_cast<std::uint8_t>(command.scalar));
        return EditStatus::Success();
    }
    if (command.key == "attachment") { SetAttachment(static_cast<std::int16_t>(command.scalar)); return EditStatus::Success(); }
    if (command.key == "elevation") { SetElevation(command.scalar); return EditStatus::Success(); }

    if (command.key == "measurement")
        return EditStatus::Fail("测量值是派生量，须改定义点（不能直接写）");
    return EditStatus::Fail("DIMENSION 不认识数值键: " + command.key);
}

std::vector<Grip> DimensionBase::Grips() const {

    std::vector<Grip> grips;
    grips.reserve(points_.size() + 1);
    for (std::size_t i = 0; i < points_.size(); ++i) {
        grips.push_back(Grip{static_cast<std::uint32_t>(i), points_[i],
                             "defPoint[" + std::to_string(i) + "]"});
    }
    grips.push_back(Grip{static_cast<std::uint32_t>(points_.size()),
                         Vec3{text_mid.x, text_mid.y, elevation_}, "textMid"});
    return grips;
}

EditStatus DimensionBase::MoveGrip(std::uint32_t index, const Vec3& to) {
    if (index < points_.size()) {
        points_[index] = to;
        MarkModelEdited();
        return EditStatus::Success();
    }
    if (index == points_.size()) {
        SetTextMid(Vec2{to.x, to.y});
        SetElevation(to.z);
        return EditStatus::Success();
    }
    return EditStatus::Fail("DIMENSION 把子序号越界（共 " + std::to_string(points_.size() + 1) +
                            " 枚）");
}

EditStatus DimensionBase::Transform(const Matrix2d& m) {

    std::vector<Vec3> pts;
    pts.reserve(points_.size());
    for (const auto& p : points_) pts.push_back(m.Apply(p));
    for (std::size_t i = 0; i < pts.size() && i < points_.size(); ++i) points_[i] = pts[i];
    SetTextMid(m.Apply(text_mid));
    SetTextRotation(text_rotation_ + m.RotationAngle());

    return EditStatus::Success();
}

}
