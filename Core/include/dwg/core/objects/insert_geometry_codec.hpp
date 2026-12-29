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

struct InsertGeometry {
    Vec3 position{0.0, 0.0, 0.0};
    std::uint8_t scale_flag = 3;
    double scale_x = 1.0;
    double scale_y = 1.0;
    double scale_z = 1.0;
    double rotation = 0.0;
    Vec3 extrusion{0.0, 0.0, 1.0};
    bool has_attribs = false;
    std::int32_t num_owned = 0;
    bool is_minsert = false;
    std::int16_t num_columns = 0;
    std::int16_t num_rows = 0;
    double column_spacing = 0.0;
    double row_spacing = 0.0;
};

[[nodiscard]] bool TryParseInsertGeometry(io::BitReader& br, DwgVersion version,
                                          bool is_minsert, InsertGeometry* out);

void WriteInsertGeometry(io::BitWriter& w, DwgVersion version,
                         const InsertGeometry& g);

}
