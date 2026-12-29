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

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/model/geometry.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

struct Polyline2dGeometry {
    std::int16_t flag = 0;
    std::int16_t curve_type = 0;
    double start_width = 0.0;
    double end_width = 0.0;
    double thickness = 0.0;
    double elevation = 0.0;
    Vec3 extrusion{0.0, 0.0, 1.0};
    std::int32_t num_owned = 0;
};

struct Vertex2dGeometry {
    std::uint8_t flag = 0;
    Vec3 position{0.0, 0.0, 0.0};
    double start_width = 0.0;
    double end_width = -1.0;
    double bulge = 0.0;
    double tangent_direction = 0.0;
};

[[nodiscard]] bool TryParsePolyline2dGeometry(io::BitReader& br, DwgVersion version,
                                              Polyline2dGeometry* out);

void WritePolyline2dGeometry(io::BitWriter& w, DwgVersion version,
                             const Polyline2dGeometry& g);

[[nodiscard]] bool TryParseVertex2dGeometry(io::BitReader& br, Vertex2dGeometry* out);

void WriteVertex2dGeometry(io::BitWriter& w, const Vertex2dGeometry& g);

}
