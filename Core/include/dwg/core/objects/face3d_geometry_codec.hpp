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

#include <array>
#include <cstdint>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/model/geometry.hpp"

namespace dwg::core::objects {

struct Face3dGeometry {
    bool invis_flags_absent = false;
    bool corner_z_is_zero = false;
    std::array<Vec3, 4> corners{};
    std::int16_t invis_flags = 0;
};

[[nodiscard]] bool TryParseFace3dGeometry(io::BitReader& br, Face3dGeometry* out);

void WriteFace3dGeometry(io::BitWriter& w, const Face3dGeometry& g);

}
