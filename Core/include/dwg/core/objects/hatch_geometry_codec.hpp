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
#include <memory>
#include <string>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/model/geometry.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

struct HatchRawTv {
    std::int16_t len = 0;
    std::vector<std::uint8_t> bytes;
};

struct HatchStringBits {
    std::string value;
    bool trailing_nul = false;
    HatchRawTv raw;
};

struct HatchCmcBits {
    std::int16_t index = 0;
    std::int32_t rgb = 0;
    std::uint8_t flag = 0;
    HatchStringBits name;
    HatchStringBits book;
};

struct HatchGradientColorBits {
    double shift_value = 0.0;
    HatchCmcBits cmc;
};

struct HatchSplineBits {
    std::int32_t degree = 0;
    bool rational = false;
    bool periodic = false;
    std::vector<double> knots;
    std::vector<Vec2> control_points;
    std::vector<double> weights;
    std::vector<Vec2> fit_points;
    bool has_fit_tangents = false;
    Vec2 start_tangent{0.0, 0.0};
    Vec2 end_tangent{0.0, 0.0};
};

struct HatchSegmentBits {
    std::uint8_t curve_type = 0;

    Vec2 p1{0.0, 0.0};
    Vec2 p2{0.0, 0.0};

    Vec2 center{0.0, 0.0};
    double radius = 0.0;
    Vec2 major_axis{0.0, 0.0};
    double ratio = 0.0;
    double start_angle = 0.0;
    double end_angle = 0.0;
    bool is_ccw = false;

    std::shared_ptr<HatchSplineBits> spline;
};

struct HatchPathBits {
    std::uint32_t flag = 0;
    bool is_polyline_path = false;

    bool bulges_present = false;
    bool closed = false;
    std::vector<Vec2> polyline_points;
    std::vector<double> bulges;

    std::vector<HatchSegmentBits> segments;
    std::int32_t boundary_handle_count = 0;
};

struct HatchPatternLineBits {
    double angle = 0.0;
    Vec2 base_point{0.0, 0.0};
    Vec2 offset{0.0, 0.0};
    std::vector<double> dashes;
};

struct HatchGeometryBits {

    std::int32_t is_gradient_fill = 0;
    std::int32_t gradient_reserved = 0;
    double gradient_angle = 0.0;
    double gradient_shift = 0.0;
    std::int32_t gradient_single_color = 0;
    double gradient_tint = 0.0;
    std::vector<HatchGradientColorBits> gradient_colors;
    HatchStringBits gradient_name;

    double elevation = 0.0;
    Vec3 extrusion{0.0, 0.0, 1.0};
    HatchStringBits pattern_name;

    bool source_strings_in_stream = false;
    bool solid_fill = false;
    bool is_associative = false;
    std::vector<HatchPathBits> paths;
    std::int16_t style = 0;
    std::int16_t pattern_type = 0;

    double pattern_angle = 0.0;
    double pattern_scale = 0.0;
    bool pattern_double = false;
    std::vector<HatchPatternLineBits> pattern_lines;

    double pixel_size = 0.0;

    std::vector<Vec2> seed_points;

    std::int64_t tail_bit_len = 0;
    std::vector<std::uint8_t> tail_bytes;

    bool had_string_region = false;
    std::int64_t region_bit_len = 0;
    std::vector<std::uint8_t> region_bytes;
};

[[nodiscard]] bool TryParseHatchGeometry(io::BitReader& br, io::BitReader* strings,
                                         DwgVersion version, std::int64_t window_end_bit,
                                         std::int64_t region_end_bit, HatchGeometryBits* out);

void WriteHatchGeometry(io::BitWriter& w, DwgVersion version, const HatchGeometryBits& g,
                        Diagnostics* diags = nullptr);

}
