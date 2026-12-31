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

    if (command.key == "dimRotation") {
        if (!std::isfinite(command.scalar)) return EditStatus::Fail("尺寸线角度须为有限数");
        auto* lin = dynamic_cast<DimensionLinear*>(this);
        if (lin == nullptr) return EditStatus::Fail("该标注子型没有尺寸线角度槽");
        lin->SetDimRotation(command.scalar);
        MarkModelEdited();
        return EditStatus::Success();
    }
    if (command.key == "textFlags") {
        if (command.scalar < 0.0 || command.scalar > 255.0)
            return EditStatus::Fail("文字标志必须在 0..255");
        SetTextFlags(static_cast<std::uint8_t>(command.scalar));
        return EditStatus::Success();
    }
    if (command.key == "attachment") { SetAttachment(static_cast<std::int16_t>(command.scalar)); return EditStatus::Success(); }
    if (command.key == "elevation") { SetElevation(command.scalar); return EditStatus::Success(); }

    {
        auto store_override = [this](std::int16_t code, double value) {
            auto pairs = dim_style_overrides_;
            bool replaced = false;
            for (auto& kv : pairs) {
                if (kv.first == code) {
                    kv.second = value;
                    replaced = true;
                    break;
                }
            }
            if (!replaced) pairs.emplace_back(code, value);
            SetDimStyleOverrides(std::move(pairs));
        };

        if (command.key == "dimArrowSize") {
            if (!std::isfinite(command.scalar) || command.scalar <= 0.0)
                return EditStatus::Fail("箭头大小必须为正有限值");
            store_override(41, command.scalar);
            return EditStatus::Success();
        }
        if (command.key == "dimExtOffset") {
            if (!std::isfinite(command.scalar) || command.scalar < 0.0)
                return EditStatus::Fail("尺寸界线偏移必须为非负有限值");
            store_override(42, command.scalar);
            return EditStatus::Success();
        }
        if (command.key == "dimExtExtend") {
            if (!std::isfinite(command.scalar) || command.scalar < 0.0)
                return EditStatus::Fail("尺寸界线范围必须为非负有限值");
            store_override(44, command.scalar);
            return EditStatus::Success();
        }
        if (command.key == "dimTextHeight") {
            if (!std::isfinite(command.scalar) || command.scalar <= 0.0)
                return EditStatus::Fail("文字高度必须为正有限值");
            store_override(140, command.scalar);
            return EditStatus::Success();
        }
        if (command.key == "dimTextOffset") {
            if (!std::isfinite(command.scalar) || command.scalar < 0.0)
                return EditStatus::Fail("文字偏移必须为非负有限值");
            store_override(147, command.scalar);
            return EditStatus::Success();
        }
    }

    if (command.key == "measurement")
        return EditStatus::Fail("测量值是派生量，须改定义点（不能直接写）");
    return EditStatus::Fail("DIMENSION 不认识数值键: " + command.key);
}

bool DimensionBase::LinearDimFrame(Vec3& dim_start, Vec3& dir) const {
    if ((subtype_ != DimSubtype::kLinear && subtype_ != DimSubtype::kAligned) ||
        points_.size() < 3)
        return false;
    const Vec3& p0 = points_[0];
    const Vec3& p1 = points_[1];
    const Vec3& pd = points_[2];
    double dx = 1.0;
    double dy = 0.0;
    if (subtype_ == DimSubtype::kLinear) {

        const double a = DimLineRotation();
        dx = std::cos(a);
        dy = std::sin(a);
    } else {
        dx = p1.x - p0.x;
        dy = p1.y - p0.y;
        const double len = std::sqrt(dx * dx + dy * dy);
        if (len > 1e-12) {
            dx /= len;
            dy /= len;
        } else {
            dx = 1.0;
            dy = 0.0;
        }
    }

    const double t = (p0.x - pd.x) * dx + (p0.y - pd.y) * dy;
    dim_start = Vec3{pd.x + dx * t, pd.y + dy * t, pd.z};
    dir = Vec3{dx, dy, 0.0};
    return true;
}

std::vector<Grip> DimensionBase::Grips() const {

    Vec3 dim_start{};
    Vec3 dir{};
    if (LinearDimFrame(dim_start, dir)) {
        return {
            Grip{0u, points_[0], "defPoint[0]"},
            Grip{1u, points_[1], "defPoint[1]"},
            Grip{2u, dim_start, "dimLineStart"},
            Grip{3u, points_[2], "defPoint[2]"},
            Grip{4u, Vec3{text_mid.x, text_mid.y, elevation_}, "textMid"},
        };
    }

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
    Vec3 dim_start{};
    Vec3 dir{};
    if (LinearDimFrame(dim_start, dir)) {
        if (index == 0u || index == 1u) {
            points_[index] = to;
            MarkModelEdited();
            return EditStatus::Success();
        }
        if (index == 2u) {

            const double px = -dir.y;
            const double py = dir.x;
            const double delta = (to.x - dim_start.x) * px + (to.y - dim_start.y) * py;
            points_[2] = Vec3{points_[2].x + px * delta, points_[2].y + py * delta, points_[2].z};
            MarkModelEdited();
            return EditStatus::Success();
        }
        if (index == 3u) {
            points_[2] = to;
            MarkModelEdited();
            return EditStatus::Success();
        }
        if (index == 4u) {
            SetTextMid(Vec2{to.x, to.y});
            SetElevation(to.z);
            return EditStatus::Success();
        }
        return EditStatus::Fail("DIMENSION 把子序号越界（共 5 枚）");
    }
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
