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
#include "dwg/core/objects/table_geometry_codec.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

struct TableContentCompanionValue {
    bool r2007_plus = false;
    bool has_string_region = false;
    TableThickBody body;
};

[[nodiscard]] bool TryParseTableContentFrame(io::BitReader& br, DwgVersion version,
                                             std::int64_t data_end_bits,
                                             TableContentCompanionValue* out);

void WriteTableContentFrame(io::BitWriter& w, DwgVersion version,
                            const TableContentCompanionValue& g,
                            std::int64_t* string_payload_bits = nullptr);

struct TableGeometryCompanionValue {
    bool r2007_plus = false;
    bool has_strings = false;
    struct Block {
        double top_left_x = 0, top_left_y = 0, top_left_z = 0;
        double center_x = 0, center_y = 0, center_z = 0;
        double content_width = 0, content_height = 0;
        double width = 0, height = 0;
        std::uint32_t unknown = 0;
    };
    struct Cell {
        std::uint32_t geom_data_flag = 0;
        double width_with_gap = 0.0;
        double height_with_gap = 0.0;
        std::vector<Block> blocks;
    };
    std::int32_t rows = 0;
    std::int32_t cols = 0;
    std::vector<Cell> cells;
};

[[nodiscard]] bool TryParseTableGeometryFrame(io::BitReader& br, DwgVersion version,
                                              TableGeometryCompanionValue* out);

void WriteTableGeometryFrame(io::BitWriter& w, DwgVersion version,
                             const TableGeometryCompanionValue& g);

[[nodiscard]] bool SpliceTableContentRowGrow(
    std::span<const std::uint8_t> objects, std::uint64_t ms_start, std::uint64_t frame_end,
    DwgVersion version, int at, int count, std::vector<std::uint8_t>* out, std::string* why);

}
