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

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/model/geometry.hpp"

namespace dwg::core::objects {

struct CircleGeometry {
    Vec3 center{0.0, 0.0, 0.0};
    double radius = 0.0;
    double thickness = 0.0;
    Vec3 extrusion{0.0, 0.0, 1.0};
};

struct ArcGeometry {
    Vec3 center{0.0, 0.0, 0.0};
    double radius = 0.0;
    double start_angle = 0.0;
    double end_angle = 0.0;
    double thickness = 0.0;
    Vec3 extrusion{0.0, 0.0, 1.0};
};

[[nodiscard]] bool TryParseCircleGeometry(io::BitReader& br, CircleGeometry* out);

void WriteCircleGeometry(io::BitWriter& w, const CircleGeometry& g);

[[nodiscard]] bool TryParseArcGeometry(io::BitReader& br, ArcGeometry* out);

void WriteArcGeometry(io::BitWriter& w, const ArcGeometry& g);

}
