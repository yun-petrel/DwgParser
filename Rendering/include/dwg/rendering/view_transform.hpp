#pragma once

#include <cstdint>

#include "dwg/core/model/geometry.hpp"
#include "dwg/rendering/draw_device.hpp"

namespace dwg::rendering {

class ViewTransform {
public:
    static ViewTransform From(const Viewport& viewport) noexcept;

    [[nodiscard]] double Scale() const noexcept { return scale_; }
    [[nodiscard]] double OffsetX() const noexcept { return offset_x_; }
    [[nodiscard]] double OffsetY() const noexcept { return offset_y_; }

    [[nodiscard]] dwg::core::Vec2 Apply(const dwg::core::Vec2& world) const noexcept {
        return dwg::core::Vec2{offset_x_ + scale_ * world.x, offset_y_ - scale_ * world.y};
    }

    [[nodiscard]] double ApplyLength(double world_length) const noexcept {
        return scale_ * world_length;
    }

private:
    double scale_ = 1.0;
    double offset_x_ = 0.0;
    double offset_y_ = 0.0;
};

}
