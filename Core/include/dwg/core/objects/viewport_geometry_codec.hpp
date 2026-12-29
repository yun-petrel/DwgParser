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

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core {
class Diagnostics;
}

namespace dwg::core::objects {

struct ViewportAmbientColor {
    std::int16_t index = 0;
    std::uint32_t rgb = 0;
    std::uint8_t flag = 0;
    bool has_name = false;
    std::string name;
    bool name_trailing_nul = false;
    bool has_book = false;
    std::string book;
    bool book_trailing_nul = false;
};

struct ViewportGeometry {
    double center_x = 0.0;
    double center_y = 0.0;
    double elevation = 0.0;
    double width = 0.0;
    double height = 0.0;
    double view_target_x = 0.0;
    double view_target_y = 0.0;
    double view_target_z = 0.0;
    double view_dir_x = 0.0;
    double view_dir_y = 0.0;
    double view_dir_z = 1.0;
    double twist = 0.0;
    double view_size = 0.0;
    double lens_length = 0.0;
    double front_clip_z = 0.0;
    double back_clip_z = 0.0;
    double snap_angle = 0.0;
    double view_center_x = 0.0;
    double view_center_y = 0.0;
    double snap_base_x = 0.0;
    double snap_base_y = 0.0;
    double snap_unit_x = 0.0;
    double snap_unit_y = 0.0;
    double grid_unit_x = 0.0;
    double grid_unit_y = 0.0;
    std::int16_t circle_zoom = 0;
    std::int16_t grid_major = 0;
    std::int32_t num_frozen_layers = 0;
    std::int32_t status_flag = 0;
    std::string style_sheet;
    bool style_sheet_trailing_nul = false;
    std::uint8_t render_mode = 0;
    bool ucs_at_origin = false;
    bool ucs_vp = false;
    double ucs_origin_x = 0.0;
    double ucs_origin_y = 0.0;
    double ucs_origin_z = 0.0;
    double ucs_x_dir_x = 1.0;
    double ucs_x_dir_y = 0.0;
    double ucs_x_dir_z = 0.0;
    double ucs_y_dir_x = 0.0;
    double ucs_y_dir_y = 1.0;
    double ucs_y_dir_z = 0.0;
    double ucs_elevation = 0.0;
    std::int16_t ucs_ortho_view = 0;
    std::int16_t shade_plot = 0;
    bool has_lighting = false;
    bool use_default_lights = false;
    std::uint8_t lighting_type = 0;
    double brightness = 0.0;
    double contrast = 0.0;
    ViewportAmbientColor ambient;
};

[[nodiscard]] bool TryParseViewportFrame(io::BitReader& br, io::BitReader* strings,
                                         DwgVersion version, ViewportGeometry* out);

void WriteViewportFrame(io::BitWriter& w, DwgVersion version, const ViewportGeometry& g,
                        Diagnostics* diags = nullptr);

}
