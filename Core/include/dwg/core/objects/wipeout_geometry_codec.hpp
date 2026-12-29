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
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/model/geometry.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

struct WipeoutGeometry {
    std::int32_t class_version = 0;
    Vec3 insert_point{};
    Vec3 u_vector{1.0, 0.0, 0.0};
    Vec3 v_vector{0.0, 1.0, 0.0};
    double image_width = 0.0;
    double image_height = 0.0;

    bool has_inline_handles = true;
    io::HandleReference image_def{};
    std::int16_t display_props = 0;
    bool clipping = false;
    std::uint8_t brightness = 50;
    std::uint8_t contrast = 50;
    std::uint8_t fade = 0;
    io::HandleReference image_def_reactor{};
    bool clip_mode = false;
    std::int16_t clip_boundary_type = 0;
    std::vector<Vec2> clip_vertices;
};

[[nodiscard]] bool TryParseWipeoutGeometry(io::BitReader& br, DwgVersion version,
                                           WipeoutGeometry* out);

void WriteWipeoutGeometry(io::BitWriter& w, DwgVersion version, const WipeoutGeometry& g);

}
