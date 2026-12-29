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

struct MLeaderColorValue {
    std::int16_t index = 0;
    std::uint32_t rgb = 0;
    std::uint8_t flag = 0;
    std::string name;
    bool name_trailing_nul = false;
    std::string book_name;
    bool book_name_trailing_nul = false;
};

struct MLeaderBreakPair {
    Vec3 from{};
    Vec3 to{};
};

struct MLeaderLineValue {
    std::vector<Vec3> points;
    std::vector<MLeaderBreakPair> breaks;
    std::int64_t line_index = 0;

    std::int16_t type = 0;
    MLeaderColorValue color;
    std::int64_t line_weight = 0;
    double arrow_size = 0.0;
    std::int64_t flags = 0;
};

struct MLeaderNodeValue {
    bool has_last_leader_line_point = false;
    bool has_dogleg = false;
    Vec3 last_leader_line_point{};
    Vec3 dogleg_vector{};
    std::vector<MLeaderBreakPair> breaks;
    std::int64_t branch_index = 0;
    double dogleg_length = 0.0;
    std::vector<MLeaderLineValue> lines;
    std::int16_t attach_dir = 0;
};

struct MLeaderBlockLabelValue {
    std::string text;
    bool text_trailing_nul = false;
    std::int16_t ui_index = 0;
    double width = 0.0;
};

struct MLeaderGeometry {

    std::int16_t class_version = 0;

    std::vector<MLeaderNodeValue> leaders;

    double context_scale = 0.0;
    Vec3 content_base{};
    double mtext_height = 0.0;
    double ctx_arrow_size = 0.0;
    double landing_gap = 0.0;
    std::int16_t ctx_text_left = 0;
    std::int16_t ctx_text_right = 0;
    std::int16_t ctx_text_angle_type = 0;
    std::int16_t ctx_text_alignment = 0;
    bool has_text_content = false;

    std::string content_text;
    bool content_text_trailing_nul = false;
    Vec3 content_normal{};
    Vec3 content_location{};
    Vec3 content_direction{};
    double content_rotation = 0.0;
    double content_width = 0.0;
    double content_height = 0.0;
    double mtext_line_spacing_factor = 0.0;
    std::int16_t mtext_line_spacing_style = 0;
    MLeaderColorValue context_text_color;
    std::int16_t mtext_alignment = 0;
    std::int16_t mtext_flow = 0;
    MLeaderColorValue context_background_color;
    double mtext_bg_scale = 0.0;
    std::int64_t mtext_bg_transparency = 0;
    bool mtext_is_bg_fill = false;
    bool mtext_is_bg_mask_fill = false;
    std::int16_t mtext_col_type = 0;
    bool mtext_is_height_auto = false;
    double mtext_col_width = 0.0;
    double mtext_col_gutter = 0.0;
    bool mtext_is_col_flow_reversed = false;
    std::vector<double> mtext_col_sizes;
    bool mtext_word_break = false;
    bool mtext_unknown_tail_bit = false;

    bool has_block_content = false;
    Vec3 context_block_normal{};
    Vec3 context_block_location{};
    Vec3 context_block_scale{};
    double context_block_rotation = 0.0;
    MLeaderColorValue context_block_color;
    std::array<double, 16> context_block_transform{};

    Vec3 base{};
    Vec3 base_dir{};
    Vec3 base_vert{};
    bool is_normal_reversed = false;

    std::int16_t ctx_text_top = 0;
    std::int16_t ctx_text_bottom = 0;

    std::int64_t override_flags = 0;
    std::int16_t type_bs = 0;
    MLeaderColorValue top_line_color;
    std::int64_t top_line_weight = 0;
    bool has_landing = false;
    bool has_dogleg = false;
    double dogleg_length = 0.0;
    double top_arrow_size = 0.0;
    std::int16_t style_content = 0;
    std::int16_t text_left = 0;
    std::int16_t text_right = 0;
    std::int16_t text_angle_type = 0;
    std::int16_t text_alignment = 0;
    MLeaderColorValue top_text_color;
    bool has_text_frame = false;
    MLeaderColorValue top_block_color;
    Vec3 block_scale{};
    double block_rotation = 0.0;
    std::int16_t style_attachment = 0;
    bool is_annotative = false;

    std::vector<std::uint8_t> arrowhead_defaults;

    std::vector<MLeaderBlockLabelValue> block_labels;
    bool is_neg_text_dir = false;
    std::int16_t ipe_alignment = 0;
    std::int16_t justification = 0;
    double scale_factor = 0.0;

    std::int16_t attach_dir = 0;
    std::int16_t attach_top = 0;
    std::int16_t attach_bottom = 0;
    bool is_text_extended = false;

    bool has_string_region = false;
};

[[nodiscard]] bool TryParseMLeaderFrame(io::BitReader& br, DwgVersion version,
                                        MLeaderGeometry* out);

void WriteMLeaderFrame(io::BitWriter& w, DwgVersion version, const MLeaderGeometry& g,
                       Diagnostics* diags = nullptr);

}
