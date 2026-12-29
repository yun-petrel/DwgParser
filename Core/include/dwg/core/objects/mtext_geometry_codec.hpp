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
#include <string>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/model/geometry.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core {
class Diagnostics;
}

namespace dwg::core::objects {

struct MTextCmcColor {
    std::uint16_t raw = 0;
    std::uint32_t alpha = 0;
    bool has_handle = false;
    int handle_code = 0;
    std::uint64_t handle_value = 0;
    bool has_true_color = false;
    std::uint32_t true_color = 0;
    std::string color_name;
    bool color_name_trailing_nul = false;
    std::string book_name;
    bool book_name_trailing_nul = false;
};

struct MTextGeometry {
    Vec3 insertion{0.0, 0.0, 0.0};
    Vec3 extrusion{0.0, 0.0, 1.0};
    Vec3 x_axis_dir{1.0, 0.0, 0.0};
    double rect_width = 0.0;
    double rect_height = 0.0;
    double text_height = 0.0;
    std::int16_t attachment = 0;
    std::int16_t flow_dir = 0;
    double extents_height = 0.0;
    double extents_width = 0.0;
    std::string value;
    bool value_trailing_nul = false;
    std::int16_t ls_style = 0;
    double ls_factor = 1.0;
    std::uint8_t ls_unknown_b0 = 0;
    std::int64_t bg_fill_flag = 0;
    bool bg_fill_present = false;
    std::uint32_t bg_fill_scale = 0;
    MTextCmcColor bg_fill_color;
    std::uint32_t bg_fill_trans = 0;
    bool bg_fill_short_form = false;

    std::vector<std::uint8_t> tail_raw;
    std::int64_t tail_raw_bits = 0;
};

[[nodiscard]] bool TryParseMTextFrame(io::BitReader& br, io::BitReader* strings,
                                      DwgVersion version, MTextGeometry* out,
                                      std::int64_t tail_end_bit);

void WriteMTextFrame(io::BitWriter& w, DwgVersion src_version, DwgVersion dst_version,
                     const MTextGeometry& g, Diagnostics* diags = nullptr);

}
