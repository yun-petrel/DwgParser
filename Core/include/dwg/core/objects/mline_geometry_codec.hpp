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

namespace dwg::core::objects {

struct MlineLineParams {
    std::vector<double> segment_params;
    std::vector<double> area_fill_params;
};

struct MlineVertexData {
    Vec3 position{};
    Vec3 direction{};
    Vec3 miter{};
    std::vector<MlineLineParams> lines;
};

struct MlineGeometry {
    double scale = 1.0;
    std::uint8_t justification = 1;
    Vec3 base_point{};
    Vec3 extrusion{0.0, 0.0, 1.0};
    std::int16_t flags = 0;
    std::uint8_t num_lines = 0;
    std::vector<MlineVertexData> vertices;
};

[[nodiscard]] bool TryParseMlineFrame(io::BitReader& br, MlineGeometry* out);

void WriteMlineFrame(io::BitWriter& w, const MlineGeometry& g);

}
