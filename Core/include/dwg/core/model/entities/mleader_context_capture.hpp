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

#include <cmath>
#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/model/matrix2d.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core {

struct MlCtxVec {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

struct MlCtxColor {
    std::int16_t index = 0;
    std::uint32_t rgb = 0;
    std::string name;
    std::string book;
};

struct MlCtxBreak {
    MlCtxVec start;
    MlCtxVec end;
};

struct MlCtxBitRange {
    std::int64_t start = -1;
    std::int64_t end = -1;
};

struct MlCtxLineCapture {
    std::vector<MlCtxVec> points;
    std::vector<MlCtxBreak> breaks;
    std::int64_t line_index = 0;
    std::int16_t type = -1;
    MlCtxColor color;
    std::int64_t line_weight = 0;
    double arrow_size = 0.0;
    std::int64_t flags = 0;
    std::uint64_t ltype_handle = 0;
    std::uint64_t arrow_handle = 0;

    std::vector<MlCtxBitRange> point_anchors;
    std::vector<MlCtxBitRange> break_anchors;
    MlCtxBitRange arrow_size_anchor;
};

struct MlCtxRootCapture {
    bool has_last_leader_line_point = false;
    MlCtxVec last_leader_line_point;
    bool has_dogleg = false;
    MlCtxVec dogleg_vector;
    std::vector<MlCtxBreak> breaks;
    std::int64_t branch_index = 0;
    double dogleg_length = 0.0;
    std::vector<MlCtxLineCapture> lines;
    std::int16_t attach_dir = -1;

    MlCtxBitRange last_pt_anchor;
    MlCtxBitRange dogleg_vec_anchor;
    std::vector<MlCtxBitRange> break_vec_anchors;
    MlCtxBitRange dogleg_length_anchor;
    MlCtxBitRange attach_dir_anchor;
};

struct MLeaderObjectContextDataCapture {

    bool captured = false;
    bool entries_captured = false;
    std::int64_t source_data_bits = 0;
    std::int64_t num_reactors = -1;
    bool xdic_missing = false;
    std::uint64_t owner_handle = 0;
    std::vector<std::uint64_t> reactor_handles;
    std::uint64_t xdic_handle = 0;
    std::int64_t handle_stream_pad_bits = -1;
    std::int64_t stop_bit = -1;
    std::int64_t walk_end_bit = 0;
    std::string fail_reason;
    std::int64_t fail_bit = 0;
    std::string entries_fail_reason;
    std::uint64_t handle = 0;

    std::int16_t class_version = -1;
    bool is_default = false;

    std::vector<MlCtxRootCapture> roots;

    double context_scale_value = 0.0;
    MlCtxVec content_base;
    double text_height = 0.0;
    double arrow_size = 0.0;
    double landing_gap = 0.0;

    MlCtxBitRange scalar_block;
    int text_height_bits = 0;
    int arrow_size_bits = 0;
    int landing_gap_bits = 0;
    MlCtxBitRange context_scale;
    MlCtxBitRange text_left;
    MlCtxBitRange text_right;
    MlCtxBitRange text_angle_type;
    MlCtxBitRange text_alignment;
    MlCtxBitRange base_point;
    MlCtxBitRange base_direction;
    MlCtxBitRange base_vertical;
    MlCtxBitRange text_top_attachment;
    MlCtxBitRange text_bottom_attachment;

    int text_label_field_index = -1;
    bool text_label_stream_editable = false;
    std::string text_label_source;

    MlCtxBitRange text_normal;
    MlCtxBitRange text_location;
    MlCtxBitRange text_direction;
    MlCtxBitRange text_rotation_range;
    MlCtxBitRange text_boundary_width_range;
    MlCtxBitRange text_boundary_height_range;
    MlCtxBitRange line_spacing_factor_range;

    MlCtxBitRange line_spacing_style_range;
    MlCtxBitRange text_alignment_point_range;
    MlCtxBitRange flow_direction_range;
    MlCtxBitRange background_scale_range;
    MlCtxBitRange background_transparency_range;
    MlCtxBitRange background_fill;
    MlCtxBitRange background_mask_fill;

    MlCtxBitRange column_type_range;
    MlCtxBitRange text_height_auto;
    MlCtxBitRange column_width_range;
    MlCtxBitRange column_gutter_range;
    MlCtxBitRange column_flow_reversed_range;
    MlCtxBitRange column_sizes_range;
    MlCtxBitRange word_break_range;
    MlCtxBitRange unknown_tail;

    std::int16_t text_left_value = -1;
    std::int16_t text_right_value = -1;
    std::int16_t text_angle_type_value = -1;
    std::int16_t text_alignment_value = -1;

    bool has_text_content = false;
    std::string text_label;
    MlCtxVec text_normal_value;
    MlCtxVec text_location_value;
    MlCtxVec text_direction_value;
    double text_rotation = 0.0;
    double text_boundary_width = 0.0;
    double text_boundary_height = 0.0;
    double line_spacing_factor = 0.0;
    std::int16_t line_spacing_style = -1;
    MlCtxColor text_color;
    std::int16_t text_alignment_point = -1;
    std::int16_t flow_direction = -1;
    MlCtxColor background_color;
    double background_scale = 0.0;
    std::int64_t background_transparency = 0;
    bool background_fill_enabled = false;
    bool background_mask_fill_on = false;
    std::int16_t column_type = -1;
    bool text_height_automatic = false;
    double column_width = 0.0;
    double column_gutter = 0.0;
    bool column_flow_reversed = false;
    std::vector<double> column_sizes;
    bool word_break = false;
    bool unknown_tail_bit = false;

    bool has_block_content = false;
    MlCtxVec block_normal;
    MlCtxVec block_location;
    MlCtxVec block_scale;
    double block_rotation = 0.0;
    MlCtxColor block_color;
    std::vector<double> block_transform;

    MlCtxVec base_point_value;
    MlCtxVec base_direction_value;
    MlCtxVec base_vertical_value;
    bool normal_reversed = false;
    std::int16_t text_top_attachment_value = -1;
    std::int16_t text_bottom_attachment_value = -1;

    std::uint64_t scale_handle = 0;
    std::uint64_t text_style_handle = 0;
    std::uint64_t block_record_handle = 0;

    bool model_edited = false;

    void SetContextScale(double v) {
        if (!std::isfinite(v) || v <= 0.0) return;
        context_scale_value = v;
        model_edited = true;
    }
    void SetTextHeight(double v) { if (std::isfinite(v)) { text_height = v; model_edited = true; } }
    void SetArrowSize(double v) { if (std::isfinite(v)) { arrow_size = v; model_edited = true; } }
    void SetLandingGap(double v) { if (std::isfinite(v)) { landing_gap = v; model_edited = true; } }

    void SetTextLeft(std::int16_t v) { text_left_value = v; model_edited = true; }
    void SetTextRight(std::int16_t v) { text_right_value = v; model_edited = true; }
    void SetTextAngleType(std::int16_t v) { text_angle_type_value = v; model_edited = true; }
    void SetTextAlignment(std::int16_t v) { text_alignment_value = v; model_edited = true; }

    void SetBasePoint(const MlCtxVec& v) { if (IsVec(v)) { base_point_value = v; model_edited = true; } }
    void SetBaseDirection(const MlCtxVec& v) { if (IsVec(v)) { base_direction_value = v; model_edited = true; } }
    void SetBaseVertical(const MlCtxVec& v) { if (IsVec(v)) { base_vertical_value = v; model_edited = true; } }

    void SetTextTopAttachment(std::int16_t v) { text_top_attachment_value = v; model_edited = true; }
    void SetTextBottomAttachment(std::int16_t v) { text_bottom_attachment_value = v; model_edited = true; }

    void SetTextNormal(const MlCtxVec& v) { if (text_normal.start >= 0 && IsVec(v)) { text_normal_value = v; model_edited = true; } }
    void SetTextLocation(const MlCtxVec& v) { if (text_location.start >= 0 && IsVec(v)) { text_location_value = v; model_edited = true; } }
    void SetTextDirection(const MlCtxVec& v) { if (text_direction.start >= 0 && IsVec(v)) { text_direction_value = v; model_edited = true; } }
    void SetTextRotation(double v) { if (text_rotation_range.start >= 0 && std::isfinite(v)) { text_rotation = v; model_edited = true; } }
    void SetTextBoundaryWidth(double v) { if (text_boundary_width_range.start >= 0 && std::isfinite(v)) { text_boundary_width = v; model_edited = true; } }
    void SetTextBoundaryHeight(double v) { if (text_boundary_height_range.start >= 0 && std::isfinite(v)) { text_boundary_height = v; model_edited = true; } }
    void SetLineSpacingFactor(double v) { if (line_spacing_factor_range.start >= 0 && std::isfinite(v)) { line_spacing_factor = v; model_edited = true; } }
    void SetLineSpacingStyle(std::int16_t v) { if (line_spacing_style_range.start >= 0) { line_spacing_style = v; model_edited = true; } }
    void SetTextAlignmentPoint(std::int16_t v) { if (text_alignment_point_range.start >= 0) { text_alignment_point = v; model_edited = true; } }
    void SetFlowDirection(std::int16_t v) { if (flow_direction_range.start >= 0) { flow_direction = v; model_edited = true; } }
    void SetBackgroundScale(double v) { if (background_scale_range.start >= 0 && std::isfinite(v)) { background_scale = v; model_edited = true; } }
    void SetBackgroundTransparency(std::int64_t v) { if (background_transparency_range.start >= 0 && v >= 0 && v <= 0xFFFFFFFFll) { background_transparency = v; model_edited = true; } }
    void SetBackgroundFill(bool v) { if (background_fill.start >= 0) { background_fill_enabled = v; model_edited = true; } }
    void SetBackgroundMaskFill(bool v) { if (background_mask_fill.start >= 0) { background_mask_fill_on = v; model_edited = true; } }
    void SetColumnType(std::int16_t v) { if (column_type_range.start >= 0) { column_type = v; model_edited = true; } }
    void SetTextHeightAutomatic(bool v) { if (text_height_auto.start >= 0) { text_height_automatic = v; model_edited = true; } }
    void SetColumnWidth(double v) { if (column_width_range.start >= 0 && std::isfinite(v)) { column_width = v; model_edited = true; } }
    void SetColumnGutter(double v) { if (column_gutter_range.start >= 0 && std::isfinite(v)) { column_gutter = v; model_edited = true; } }
    void SetColumnFlowReversed(bool v) { if (column_flow_reversed_range.start >= 0) { column_flow_reversed = v; model_edited = true; } }

    void SetColumnSizes(const std::vector<double>& sizes) {
        if (column_sizes_range.start < 0 || sizes.size() > 1000) return;
        for (double v : sizes) if (!std::isfinite(v)) return;
        column_sizes = sizes;
        model_edited = true;
    }
    void SetWordBreak(bool v) { if (word_break_range.start >= 0) { word_break = v; model_edited = true; } }
    void SetUnknownTail(bool v) { if (unknown_tail.start >= 0) { unknown_tail_bit = v; model_edited = true; } }

    void ApplyTransform(const Matrix2d& m);

private:
    [[nodiscard]] static bool IsVec(const MlCtxVec& v) {
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
    }

public:
};

[[nodiscard]] MLeaderObjectContextDataCapture TryDecodeMLeaderObjectContextData(
    std::span<const std::uint8_t> data, DwgVersion version,
    std::int64_t carry_start_bit, std::int64_t handle_stream_start_bit,
    std::int64_t body_start_bit, std::int64_t body_end_bit,
    std::uint64_t mapped_handle, std::uint16_t legacy_codepage);

}
