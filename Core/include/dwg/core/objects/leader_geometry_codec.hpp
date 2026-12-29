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

#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/model/geometry.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

struct LeaderGeometry {
    bool unknown_bit1 = false;
    std::int16_t annot_type = 0;
    std::int16_t path_type = 0;
    std::vector<Vec3> points;
    Vec3 origin{0.0, 0.0, 0.0};
    Vec3 extrusion{0.0, 0.0, 1.0};
    Vec3 x_direction{1.0, 0.0, 0.0};
    Vec3 insertion_offset{0.0, 0.0, 0.0};
    Vec3 end_point_projection{0.0, 0.0, 0.0};
    double box_height = 0.0;
    double box_width = 0.0;
    bool hookline_dir = false;
    bool arrowhead_on = false;
    std::int16_t arrowhead_type = 0;
};

[[nodiscard]] bool TryParseLeaderGeometry(io::BitReader& br, DwgVersion version, LeaderGeometry* out);

void WriteLeaderGeometry(io::BitWriter& w, DwgVersion version, const LeaderGeometry& g);

}
