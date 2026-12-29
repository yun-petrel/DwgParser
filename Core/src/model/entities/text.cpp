#include "dwg/core/model/entities/text.hpp"

#include <cmath>
#include <iomanip>
#include <sstream>

namespace dwg::core {
namespace {

constexpr double kNominalCharWidth = 0.6;

std::string FormatPoint(const Vec2& p) {
    std::ostringstream os;
    os << std::fixed << std::setprecision(4) << p.x << ',' << p.y;
    return os.str();
}

std::string Hex(EntityHandle h) {
    std::ostringstream os;
    os << std::hex << std::uppercase << h;
    return os.str();
}

bool IsModeInRange(double v, double lo, double hi) {
    return std::isfinite(v) && v >= lo && v <= hi && v == std::floor(v);
}

double WidthMagnitude(double wf) {
    return (std::isfinite(wf) && wf != 0.0) ? std::abs(wf) : 1.0;
}

double MirrorWidthFactor(double wf) {
    const double clean = (std::isfinite(wf) && wf != 0.0) ? wf : 1.0;
    return -clean;
}

}

Box3 TextBase::TextBounds() const {

    Box3 box;
    const bool aligned = horiz_mode_ != 0 || vert_mode_ != 0;
    const Vec2 origin = aligned ? alignment_point_ : insertion_;
    const double w = static_cast<double>(value_.size()) * height_ * kNominalCharWidth *
                     WidthMagnitude(width_factor_);
    const double h = height_;
    if (w <= 0.0 && h <= 0.0) return box;
    const double cos_r = std::cos(rotation_);
    const double sin_r = std::sin(rotation_);

    const Vec2 corners[4] = {
        Vec2{origin.x, origin.y},
        Vec2{origin.x + w * cos_r, origin.y + w * sin_r},
        Vec2{origin.x - h * sin_r, origin.y + h * cos_r},
        Vec2{origin.x - h * sin_r + w * cos_r, origin.y + h * cos_r + w * sin_r},
    };
    for (const auto& c : corners) box.Add(Vec3{c.x, c.y, elevation_});
    return box;
}

Box3 TextBase::Bounds() const { return TextBounds(); }

bool TextBase::HitTest(const Vec3& point, double tolerance) const {

    if (!(tolerance >= 0.0) || !std::isfinite(tolerance)) return false;

    const bool aligned = horiz_mode_ != 0 || vert_mode_ != 0;
    const Vec2 origin = aligned ? alignment_point_ : insertion_;
    const double cos_r = std::cos(-rotation_);
    const double sin_r = std::sin(-rotation_);
    const double dx = point.x - origin.x;
    const double dy = point.y - origin.y;
    const double lx = dx * cos_r - dy * sin_r;
    const double ly = dx * sin_r + dy * cos_r;
    if (std::abs(point.z - elevation_) > tolerance) return false;
    const double w = static_cast<double>(value_.size()) * height_ * kNominalCharWidth *
                     WidthMagnitude(width_factor_);
    const double h = height_;
    return lx >= -tolerance && lx <= w + tolerance && ly >= -tolerance && ly <= h + tolerance;
}

std::vector<Grip> TextBase::Grips() const {

    const bool aligned = horiz_mode_ != 0 || vert_mode_ != 0;
    const Vec2 grip_at = aligned ? alignment_point_ : insertion_;
    return {Grip{0, Vec3{grip_at.x, grip_at.y, elevation_},
                 aligned ? "alignment" : "insertion"}};
}

EditStatus TextBase::MoveGrip(std::uint32_t index, const Vec3& to) {
    if (index != 0) return EditStatus::Fail("文字面只有 0 号把子（对正文字为 alignment）");

    const bool aligned = horiz_mode_ != 0 || vert_mode_ != 0;
    const Vec2 from = aligned ? alignment_point_ : insertion_;
    const double dx = to.x - from.x;
    const double dy = to.y - from.y;
    SetInsertion(Vec2{insertion_.x + dx, insertion_.y + dy});
    SetElevation(to.z);
    SetAlignmentPoint(Vec2{alignment_point_.x + dx, alignment_point_.y + dy});
    return EditStatus::Success();
}

EditStatus TextBase::Translate(const Vec3& delta) {
    SetInsertion(Vec2{insertion_.x + delta.x, insertion_.y + delta.y});
    SetElevation(elevation_ + delta.z);

    SetAlignmentPoint(Vec2{alignment_point_.x + delta.x, alignment_point_.y + delta.y});
    return EditStatus::Success();
}

std::string TextBase::Describe() const {
    std::ostringstream os;
    os << TypeName() << " h=0x" << Hex(HandleId()) << " @(" << FormatPoint(insertion_) << ") \""
       << value_ << '"';
    return os.str();
}

std::string AttDef::Describe() const {
    std::ostringstream os;
    os << "AttDef h=0x" << Hex(HandleId()) << " tag=\"" << Tag() << "\" prompt=\"" << Prompt()
       << "\" @(" << FormatPoint(Insertion()) << ") \"" << Value() << '"';
    return os.str();
}

std::string Attrib::Describe() const {
    std::ostringstream os;
    os << "Attrib h=0x" << Hex(HandleId()) << " tag=\"" << Tag() << "\" @("
       << FormatPoint(Insertion()) << ") \"" << Value() << '"';
    return os.str();
}

std::vector<edit::PropertyRow> TextBase::CustomProperties() const {

    return {edit::TextRow("文字", "value", value_),
            edit::NumberRow("文字", "height", edit::FormatNumber(height_)),
            edit::AngleRow("文字", "rotation", rotation_),
            edit::NumberRow("文字", "widthFactor", edit::FormatNumber(width_factor_)),
            edit::AngleRow("文字", "oblique", oblique_angle_),
            edit::EnumRowWith("文字", "horizMode", std::to_string(horiz_mode_),
                              {edit::PropertyChoice{"0", "左"}, edit::PropertyChoice{"1", "中"},
                               edit::PropertyChoice{"2", "右"}, edit::PropertyChoice{"3", "对齐"},
                               edit::PropertyChoice{"4", "正中"}, edit::PropertyChoice{"5", "布满"}}),
            edit::EnumRowWith("文字", "vertMode", std::to_string(vert_mode_),
                              {edit::PropertyChoice{"0", "基线"}, edit::PropertyChoice{"1", "底"},
                               edit::PropertyChoice{"2", "中"}, edit::PropertyChoice{"3", "顶"}}),
            edit::NumberRow("文字", "alignX", edit::FormatNumber(alignment_point_.x)),
            edit::NumberRow("文字", "alignY", edit::FormatNumber(alignment_point_.y)),

            edit::NumberRow("文字", "thickness", edit::FormatNumber(thickness_)),
            edit::NumberRow("文字", "position.x", edit::FormatNumber(insertion_.x)),
            edit::NumberRow("文字", "position.y", edit::FormatNumber(insertion_.y)),
            edit::NumberRow("文字", "position.z", edit::FormatNumber(elevation_))};
}

EditStatus TextBase::Apply(const edit::EditCommand& command) {

    if (command.kind == edit::EditCommandKind::kSetScalar &&
        IsCommonScalarKey(command.key))
        return Entity::Apply(command);

    using K = edit::EditCommandKind;
    if (command.kind == K::kSetText) {
        if (command.key == "value") {
            SetValue(command.text);
            return EditStatus::Success();
        }
        return EditStatus::Fail("TEXT 族不认识文本键: " + command.key);
    }
    if (command.kind == K::kSetScalar) {
        if (command.key == "height") { SetHeight(command.scalar); return EditStatus::Success(); }
        if (command.key == "rotation") { SetRotation(command.scalar); return EditStatus::Success(); }
        if (command.key == "widthFactor") { SetWidthFactor(command.scalar); return EditStatus::Success(); }

        if (command.key == "horizMode") {
            if (!IsModeInRange(command.scalar, 0.0, 5.0))
                return EditStatus::Fail("水平对正码必须是 0..5 的整数");
            SetHorizMode(static_cast<std::int16_t>(command.scalar));
            return EditStatus::Success();
        }
        if (command.key == "vertMode") {
            if (!IsModeInRange(command.scalar, 0.0, 3.0))
                return EditStatus::Fail("垂直对正码必须是 0..3 的整数");
            SetVertMode(static_cast<std::int16_t>(command.scalar));
            return EditStatus::Success();
        }
        if (command.key == "alignX" || command.key == "alignY") {
            if (!std::isfinite(command.scalar))
                return EditStatus::Fail("对齐点坐标必须是有限数");
            const double x = (command.key == "alignX") ? command.scalar : alignment_point_.x;
            const double y = (command.key == "alignY") ? command.scalar : alignment_point_.y;
            SetAlignmentPoint(Vec2{x, y});
            return EditStatus::Success();
        }
        if (command.key == "position.z") {
            if (!std::isfinite(command.scalar))
                return EditStatus::Fail("文字标高必须是有限数");

            SetElevation(command.scalar);
            return EditStatus::Success();
        }
        if (command.key == "oblique") { SetObliqueAngle(command.scalar); return EditStatus::Success(); }

        if (command.key == "thickness") { SetThickness(command.scalar); return EditStatus::Success(); }
        if (command.key == "position.x" || command.key == "position.y") {
            if (!std::isfinite(command.scalar))
                return EditStatus::Fail("插入点坐标必须是有限数");
            Vec2 p = insertion_;
            if (command.key == "position.x") p.x = command.scalar;
            if (command.key == "position.y") p.y = command.scalar;
            SetInsertion(p);
            return EditStatus::Success();
        }
        if (command.key == "justify") {

            const double raw = command.scalar;
            if (!std::isfinite(raw) || raw < 0.0 || raw > 23.0 || raw != std::floor(raw))
                return EditStatus::Fail("对正码必须是合法档");
            const int code = static_cast<int>(raw);
            const int vert = code / 6;
            const int horiz = code % 6;
            if (vert > 3 || (vert > 0 && horiz > 2))
                return EditStatus::Fail("对正码不是 AutoCAD 合法对正档");
            SetHorizMode(static_cast<std::int16_t>(horiz));
            SetVertMode(static_cast<std::int16_t>(vert));
            return EditStatus::Success();
        }
        if (command.key == "upsideDown" || command.key == "backward") {
            if (!std::isfinite(command.scalar))
                return EditStatus::Fail("文字生成标志必须是有限数");
            std::int16_t flags = generation_flags_;
            const std::int16_t bit = (command.key == "upsideDown") ? 4 : 2;
            if (command.scalar != 0.0) {
                flags = static_cast<std::int16_t>(flags | bit);
            } else {
                flags = static_cast<std::int16_t>(flags & ~bit);
            }
            SetGenerationFlags(flags);
            return EditStatus::Success();
        }

        if (command.key == "styleHandle") {
            constexpr double kMaxExactHandle = 9007199254740991.0;
            const double v = command.scalar;
            if (!std::isfinite(v) || v < 0.0 || v > kMaxExactHandle ||
                v != std::floor(v)) {
                return EditStatus::Fail("文字样式句柄必须是非负整数");
            }
            SetStyleHandle(static_cast<EntityHandle>(v));
            MarkModelEdited();
            return EditStatus::Success();
        }
        return EditStatus::Fail("TEXT 族不认识数值键: " + command.key);
    }
    return Entity::Apply(command);
}

EditStatus TextBase::Transform(const Matrix2d& m) {

    SetInsertion(m.Apply(insertion_));

    SetAlignmentPoint(m.Apply(alignment_point_));
    const double scale = m.AverageScale();
    if (scale > 0.0) SetHeight(height_ * scale);
    if (m.IsMirrored()) {

        SetRotation(-rotation_ + m.RotationAngle());
        SetWidthFactor(MirrorWidthFactor(width_factor_));
    } else {
        SetRotation(rotation_ + m.RotationAngle());
    }
    return EditStatus::Success();
}

}
