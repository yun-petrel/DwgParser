#include "dwg/core/model/entities/wipeout.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

#include "dwg/core/model/geometry.hpp"

namespace dwg::core {
namespace {

bool PointInPolygon(const std::vector<Vec2>& ring, const Vec2& p) noexcept {
    bool inside = false;
    for (std::size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++) {
        const Vec2& a = ring[i];
        const Vec2& b = ring[j];
        if ((a.y > p.y) != (b.y > p.y)) {
            const double t = (p.y - a.y) / (b.y - a.y);
            if (p.x < a.x + t * (b.x - a.x)) inside = !inside;
        }
    }
    return inside;
}

}

bool Wipeout::Degenerate() const noexcept {

    if (!(image_width_ > 0.0) || !(image_height_ > 0.0)) return true;
    if (IsRectangular()) return clip_vertices_.size() < 2;
    return clip_vertices_.size() < 3;
}

Box3 Wipeout::Bounds() const {
    Box3 box;

    if (!clip_vertices_.empty()) {
        for (const auto& p : clip_vertices_)
            box.Add(Vec3{p.x, p.y, insert_point_.z});
        return box;
    }
    const double w = std::isfinite(image_width_) ? image_width_ : 0.0;
    const double h = std::isfinite(image_height_) ? image_height_ : 0.0;
    const double us[4] = {0.0, 1.0, 1.0, 0.0};
    const double vs[4] = {0.0, 0.0, 1.0, 1.0};
    for (int i = 0; i < 4; ++i) {
        box.Add(Vec3{insert_point_.x + u_vector_.x * w * us[i] + v_vector_.x * h * vs[i],
                     insert_point_.y + u_vector_.y * w * us[i] + v_vector_.y * h * vs[i],
                     insert_point_.z + u_vector_.z * w * us[i] + v_vector_.z * h * vs[i]});
    }
    return box;
}

bool Wipeout::HitTest(const Vec3& point, double tolerance) const {

    if (!(tolerance >= 0.0) || !std::isfinite(tolerance)) return false;
    if (std::abs(point.z - insert_point_.z) > tolerance) return false;
    const Vec2 p = point.Xy();
    const auto& verts = clip_vertices_;
    const std::size_t n = verts.size();
    if (n >= 3) {
        if (PointInPolygon(verts, p)) return true;
        for (std::size_t i = 0; i < n; ++i) {
            if (DistancePointToSegment(p, verts[i], verts[(i + 1) % n]) <= tolerance)
                return true;
        }
        return false;
    }
    if (n == 2) {

        const double min_x = std::min(verts[0].x, verts[1].x);
        const double max_x = std::max(verts[0].x, verts[1].x);
        const double min_y = std::min(verts[0].y, verts[1].y);
        const double max_y = std::max(verts[0].y, verts[1].y);
        return p.x >= min_x - tolerance && p.x <= max_x + tolerance &&
               p.y >= min_y - tolerance && p.y <= max_y + tolerance;
    }

    const Box3 box = Bounds();
    if (!box.IsValid()) return false;
    return box.Contains(point, tolerance);
}

std::vector<Grip> Wipeout::Grips() const {

    return {Grip{0, insert_point_, "insert"}};
}

EditStatus Wipeout::MoveGrip(std::uint32_t index, const Vec3& to) {
    if (index != 0) return EditStatus::Fail("Wipeout 只有 0 号把子（insert）");
    SetInsertPoint(to);
    return EditStatus::Success();
}

EditStatus Wipeout::Translate(const Vec3& delta) {
    insert_point_.x += delta.x;
    insert_point_.y += delta.y;
    insert_point_.z += delta.z;
    for (auto& p : clip_vertices_) {
        p.x += delta.x;
        p.y += delta.y;
    }
    MarkModelEdited();
    return EditStatus::Success();
}

std::string Wipeout::Describe() const {
    std::ostringstream os;
    os << "Wipeout h=0x" << std::hex << std::uppercase << HandleId() << std::dec << " @("
       << std::fixed << std::setprecision(4) << insert_point_.x << ',' << insert_point_.y << ") "
       << (IsRectangular() ? "rect" : "poly") << ' ' << clip_vertices_.size() << " 点"
       << (Degenerate() ? " [退化]" : "");
    return os.str();
}

std::vector<edit::PropertyRow> Wipeout::CustomProperties() const {
    return {edit::NumberRow("遮罩", "width", edit::FormatNumber(image_width_)),
            edit::NumberRow("遮罩", "height", edit::FormatNumber(image_height_)),
            edit::EnumRow("遮罩", "displayProps", std::to_string(display_props_)),
            edit::BoolRow("遮罩", "clipping", clipping_ ? "1" : "0"),
            edit::NumberRow("遮罩", "brightness", std::to_string(brightness_)),
            edit::NumberRow("遮罩", "contrast", std::to_string(contrast_)),
            edit::NumberRow("遮罩", "fade", std::to_string(fade_)),
            edit::EnumRow("遮罩", "boundaryType", std::to_string(clip_boundary_type_), true),
            edit::BoolRow("遮罩", "degenerate", Degenerate() ? "是" : "否", true)};
}

EditStatus Wipeout::Apply(const edit::EditCommand& command) {

    if (command.kind == edit::EditCommandKind::kSetScalar &&
        IsCommonScalarKey(command.key))
        return Entity::Apply(command);

    using K = edit::EditCommandKind;
    if (command.kind != K::kSetScalar) return Entity::Apply(command);
    if (command.key == "width") {

        if (!(command.scalar > 0.0)) return EditStatus::Fail("标称框宽必须为正");
        SetImageWidth(command.scalar);
        return EditStatus::Success();
    }
    if (command.key == "height") {
        if (!(command.scalar > 0.0)) return EditStatus::Fail("标称框高必须为正");
        SetImageHeight(command.scalar);
        return EditStatus::Success();
    }
    if (command.key == "displayProps") {
        if (command.scalar < 0.0 || command.scalar > 15.0)
            return EditStatus::Fail("显示属性必须在 0..15（四位标志）");
        SetDisplayProps(static_cast<std::int16_t>(command.scalar));
        return EditStatus::Success();
    }
    if (command.key == "clipping") { SetClipping(command.scalar != 0.0); return EditStatus::Success(); }
    if (command.key == "brightness" || command.key == "contrast" || command.key == "fade") {

        if (command.scalar < 0.0 || command.scalar > 100.0)
            return EditStatus::Fail(command.key + " 必须在 0..100（百分比）");
        const auto v = static_cast<std::uint8_t>(command.scalar);
        if (command.key == "brightness") SetBrightness(v);
        else if (command.key == "contrast") SetContrast(v);
        else SetFade(v);
        return EditStatus::Success();
    }

    if (command.key == "position.x" || command.key == "position.y" ||
        command.key == "position.z") {
        if (!std::isfinite(command.scalar))
            return EditStatus::Fail("位置坐标必须有限");
        Vec3 p = insert_point_;
        if (command.key == "position.x") p.x = command.scalar;
        else if (command.key == "position.y") p.y = command.scalar;
        else p.z = command.scalar;
        SetInsertPoint(p);
        return EditStatus::Success();
    }

    if (command.key == "rotation") {
        if (!std::isfinite(command.scalar))
            return EditStatus::Fail("旋转角必须有限");
        const double cur = std::atan2(u_vector_.y, u_vector_.x);
        const double d = command.scalar - cur;
        const double c = std::cos(d), s = std::sin(d);
        const auto rot_z = [c, s](const Vec3& v) {
            return Vec3{v.x * c - v.y * s, v.x * s + v.y * c, v.z};
        };
        SetUVector(rot_z(u_vector_));
        SetVVector(rot_z(v_vector_));
        return EditStatus::Success();
    }

    if (command.key == "geomWidth" || command.key == "geomHeight") {
        if (!std::isfinite(command.scalar) || !(command.scalar > 0.0))
            return EditStatus::Fail("宽度/高度必须有限且为正");
        const Vec3& axis = command.key == "geomWidth" ? u_vector_ : v_vector_;
        const double len = std::hypot(axis.x, axis.y);
        if (!std::isfinite(len) || !(len > 1e-12))
            return EditStatus::Fail("方向向量退化，无法换算几何宽高");
        if (command.key == "geomWidth")
            SetImageWidth(command.scalar / len);
        else
            SetImageHeight(command.scalar / len);
        return EditStatus::Success();
    }

    if (command.key == "scale") {
        if (!std::isfinite(command.scalar) || !(command.scalar > 0.0))
            return EditStatus::Fail("比例必须有限且为正");
        const double old_w = image_width_;
        const double ratio =
            (std::isfinite(old_w) && old_w > 0.0 && std::isfinite(image_height_))
                ? image_height_ / old_w
                : 1.0;
        SetImageWidth(command.scalar);
        SetImageHeight(command.scalar * ratio);
        return EditStatus::Success();
    }

    if (command.key == "showImage" || command.key == "backgroundTransparent") {
        if (!std::isfinite(command.scalar))
            return EditStatus::Fail("显示属性开关必须有限");
        const std::int16_t bit =
            command.key == "showImage" ? std::int16_t{0x1} : std::int16_t{0x8};
        std::int16_t v = display_props_;
        if (command.scalar != 0.0)
            v = static_cast<std::int16_t>(v | bit);
        else
            v = static_cast<std::int16_t>(v & ~bit);
        SetDisplayProps(v);
        return EditStatus::Success();
    }
    return EditStatus::Fail("WIPEOUT 不认识数值键: " + command.key);
}

EditStatus Wipeout::Transform(const Matrix2d& m) {

    SetInsertPoint(m.Apply(insert_point_));
    for (auto& p : clip_vertices_) p = m.Apply(p);
    SetUVector(m.ApplyVector(u_vector_));
    SetVVector(m.ApplyVector(v_vector_));
    const double scale = m.AverageScale();
    if (scale > 0.0) {
        SetImageWidth(image_width_ * scale);
        SetImageHeight(image_height_ * scale);
    }
    return EditStatus::Success();
}

}
