// DwgParser - Copyright (C) 2026 yun-petrel
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as published
// by the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.
//
// SPDX-License-Identifier: AGPL-3.0-or-later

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
