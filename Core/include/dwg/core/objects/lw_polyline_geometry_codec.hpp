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

struct LwPolylineGeometry {
    std::int16_t flag = 0;
    double constant_width = 0.0;
    double elevation = 0.0;
    double thickness = 0.0;
    Vec3 extrusion{0.0, 0.0, 1.0};
    std::vector<Vec2> points;
    std::vector<double> bulges;
    std::vector<std::int32_t> vertex_ids;
    std::vector<double> start_widths;
    std::vector<double> end_widths;
};

[[nodiscard]] bool TryParseLwPolylineGeometry(io::BitReader& br, DwgVersion version,
                                              LwPolylineGeometry* out);

void WriteLwPolylineGeometry(io::BitWriter& w, DwgVersion version,
                             const LwPolylineGeometry& g);

}
