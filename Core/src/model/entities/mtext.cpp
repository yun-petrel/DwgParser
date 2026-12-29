#include "dwg/core/model/entities/mtext.hpp"

#include <algorithm>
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

Box3 MText::Bounds() const {

    const Vec3 xdir = x_axis_dir_;
    const double len = std::sqrt(xdir.x * xdir.x + xdir.y * xdir.y);
    const double ux = len > 0.0 ? xdir.x / len : 1.0;
    const double uy = len > 0.0 ? xdir.y / len : 0.0;
    double w = rect_width_;
    double h = rect_height_;
    if (w <= 0.0) w = extents_width_;
    if (h <= 0.0) {
        const int lines = static_cast<int>(std::count(value_.begin(), value_.end(), '\n')) + 1;
        h = static_cast<double>(lines) * height_;
    }
    Box3 box;
    if (w <= 0.0 || h <= 0.0) return box;

    const Vec3 p0 = insertion_;
    const Vec3 p1{p0.x + w * ux, p0.y + w * uy, p0.z};
    const Vec3 p2{p0.x - h * uy, p0.y + h * ux, p0.z};
    const Vec3 p3{p1.x - h * uy, p1.y + h * ux, p1.z};
    box.Add(p0).Add(p1).Add(p2).Add(p3);
    return box;
}

bool MText::HitTest(const Vec3& point, double tolerance) const {

    if (!(tolerance >= 0.0) || !std::isfinite(tolerance)) return false;

    const Vec3 xdir = x_axis_dir_;
    const double len = std::sqrt(xdir.x * xdir.x + xdir.y * xdir.y);
    const double ux = len > 0.0 ? xdir.x / len : 1.0;
    const double uy = len > 0.0 ? xdir.y / len : 0.0;
    double w = rect_width_;
    double h = rect_height_;
    if (w <= 0.0) w = extents_width_;
    if (h <= 0.0) {
        const int lines = static_cast<int>(std::count(value_.begin(), value_.end(), '\n')) + 1;
        h = static_cast<double>(lines) * height_;
    }
    if (!(w > 0.0) || !(h > 0.0)) return false;
    if (std::abs(point.z - insertion_.z) > tolerance) return false;

    const double dx = point.x - insertion_.x;
    const double dy = point.y - insertion_.y;
    const double lx = dx * ux + dy * uy;
    const double ly = -dx * uy + dy * ux;
    return lx >= -tolerance && lx <= w + tolerance && ly >= -tolerance && ly <= h + tolerance;
}

std::vector<Grip> MText::Grips() const {
    return {Grip{0, insertion_, "insertion"}};
}

EditStatus MText::MoveGrip(std::uint32_t index, const Vec3& to) {
    if (index != 0) return EditStatus::Fail("MText 只有 0 一枚把子（insertion）");
    SetInsertion(to);
    return EditStatus::Success();
}

EditStatus MText::Translate(const Vec3& delta) {
    SetInsertion(Vec3{insertion_.x + delta.x, insertion_.y + delta.y, insertion_.z + delta.z});
    return EditStatus::Success();
}

std::string MText::Describe() const {
    std::ostringstream os;
    os << "MText h=0x" << std::hex << std::uppercase << HandleId() << std::dec << " ("
       << FormatPoint(insertion_) << ") \"" << value_ << '"';
    return os.str();
}

std::vector<edit::PropertyRow> MText::CustomProperties() const {
    return {edit::TextRow("文字", "value", value_),
            edit::NumberRow("文字", "height", edit::FormatNumber(height_)),
            edit::NumberRow("文字", "rectWidth", edit::FormatNumber(rect_width_)),
            edit::NumberRow("文字", "rectHeight", edit::FormatNumber(rect_height_)),
            edit::AngleRow("文字", "rotation",
                           std::atan2(x_axis_dir_.y, x_axis_dir_.x)),
            edit::EnumRowWith(
                "文字", "attachment",
                edit::FormatNumber(static_cast<double>(attachment_)),
                {edit::Choice(1, "左上"), edit::Choice(2, "上中"), edit::Choice(3, "右上"),
                 edit::Choice(4, "左中"), edit::Choice(5, "正中"), edit::Choice(6, "右中"),
                 edit::Choice(7, "左下"), edit::Choice(8, "下中"), edit::Choice(9, "右下")}),

            edit::NumberRow("文字", "lineSpacingFactor",
                            edit::FormatNumber(linespace_factor_)),
            edit::EnumRowWith(
                "文字", "lineSpacingStyle",
                edit::FormatNumber(static_cast<double>(linespace_style_)),
                {edit::Choice(1, "至少"), edit::Choice(2, "恰好")}),
            edit::NumberRow("文字", "position.x", edit::FormatNumber(insertion_.x)),
            edit::NumberRow("文字", "position.y", edit::FormatNumber(insertion_.y)),
            edit::NumberRow("文字", "position.z", edit::FormatNumber(insertion_.z))};
}

EditStatus MText::Apply(const edit::EditCommand& command) {

    if (command.kind == edit::EditCommandKind::kSetScalar &&
        IsCommonScalarKey(command.key))
        return Entity::Apply(command);

    using K = edit::EditCommandKind;
    if (command.kind == K::kSetText) {
        if (command.key == "value") {
            SetValue(command.text);
            return EditStatus::Success();
        }
        return EditStatus::Fail("MTEXT 不认识文本键: " + command.key);
    }
    if (command.kind == K::kSetScalar) {
        if (command.key == "height") {
            if (command.scalar <= 0.0) return EditStatus::Fail("文字高度必须为正");
            SetHeight(command.scalar);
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
        if (command.key == "rectWidth") {
            SetRectWidth(command.scalar);
            return EditStatus::Success();
        }
        if (command.key == "rectHeight") {
            SetRectHeight(command.scalar);
            return EditStatus::Success();
        }
        if (command.key == "rotation") {

            if (!std::isfinite(command.scalar))
                return EditStatus::Fail("MTEXT 旋转角必须是有限值");
            SetXAxisDirection(
                Vec3{std::cos(command.scalar), std::sin(command.scalar), x_axis_dir_.z});
            return EditStatus::Success();
        }
        if (command.key == "position.z") {
            if (!std::isfinite(command.scalar))
                return EditStatus::Fail("MTEXT 插入点标高必须是有限数");

            SetInsertion(Vec3{insertion_.x, insertion_.y, command.scalar});
            return EditStatus::Success();
        }
        if (command.key == "position.x" || command.key == "position.y") {
            if (!std::isfinite(command.scalar))
                return EditStatus::Fail("MTEXT 插入点坐标必须是有限数");
            Vec3 p = insertion_;
            if (command.key == "position.x") p.x = command.scalar;
            else p.y = command.scalar;
            SetInsertion(p);
            return EditStatus::Success();
        }
        if (command.key == "lineSpacingFactor") {
            if (!std::isfinite(command.scalar) || command.scalar <= 0.0)
                return EditStatus::Fail("MTEXT 行距比例必须为正数");
            SetLineSpacingFactor(command.scalar);
            MarkModelEdited();
            return EditStatus::Success();
        }
        if (command.key == "lineSpacingStyle") {
            const int s = static_cast<int>(command.scalar);
            if (!std::isfinite(command.scalar) || command.scalar != static_cast<double>(s) ||
                (s != 1 && s != 2))
                return EditStatus::Fail("MTEXT 行距样式必须是 1（至少）或 2（恰好）");
            SetLineSpacingStyle(static_cast<std::int16_t>(s));
            MarkModelEdited();
            return EditStatus::Success();
        }
        if (command.key == "attachment") {

            const int a = static_cast<int>(command.scalar);
            if (command.scalar != static_cast<double>(a) || a < 1 || a > 9)
                return EditStatus::Fail("MTEXT 对齐方式必须是 1..9 的整数");
            SetAttachment(static_cast<std::int16_t>(a));
            return EditStatus::Success();
        }
        return EditStatus::Fail("MTEXT 不认识数值键: " + command.key);
    }
    return Entity::Apply(command);
}

EditStatus MText::Transform(const Matrix2d& m) {

    SetInsertion(m.Apply(insertion_));
    const double scale = m.AverageScale();
    if (scale > 0.0) SetHeight(height_ * scale);
    const Vec2 dir{x_axis_dir_.x, x_axis_dir_.y};
    const Vec2 rotated = m.ApplyVector(dir);
    SetXAxisDirection(Vec3{rotated.x, rotated.y, x_axis_dir_.z});

    const double x_scale = m.XAxisScale();
    if (x_scale > 0.0 && rect_width_ > 0.0) SetRectWidth(rect_width_ * x_scale);
    const double y_scale = m.YAxisScale();
    if (y_scale > 0.0) SetRectHeight(rect_height_ * y_scale);
    return EditStatus::Success();
}

}
