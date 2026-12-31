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

#include <cstddef>
#include <cstdint>

#include "dwg/rendering/draw_device.hpp"
#include "dwg/rendering/view_transform.hpp"

namespace dwg::rendering {

class DeviceBase : public DrawDevice {
public:

    virtual void SetDarkBackground(bool dark) noexcept { dark_ = dark; }
    [[nodiscard]] bool DarkBackground() const noexcept { return dark_; }

    void SetPointMarker(PointMarker marker) noexcept { point_marker_ = marker; }
    [[nodiscard]] PointMarker PointMarkerStyle() const noexcept { return point_marker_; }

    [[nodiscard]] std::size_t ElementCount() const noexcept { return element_count_; }

    [[nodiscard]] bool Balanced() const noexcept { return !pass_open_ && pass_count_ > 0; }

protected:
    ViewTransform transform_;
    bool pass_open_ = false;
    int pass_count_ = 0;
    std::size_t element_count_ = 0;
    bool dark_ = false;
    std::uint32_t default_ink_ = 0x000000u;
    PointMarker point_marker_ = PointMarker::kDot;
};

}
