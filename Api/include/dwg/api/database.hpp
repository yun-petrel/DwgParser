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
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "dwg/api/version.hpp"

namespace dwg::api {

class Editor;

struct Point {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

struct Bounds {
    bool valid = false;
    double min_x = 0.0;
    double min_y = 0.0;
    double min_z = 0.0;
    double max_x = 0.0;
    double max_y = 0.0;
    double max_z = 0.0;

    [[nodiscard]] double Width() const noexcept { return valid ? max_x - min_x : 0.0; }
    [[nodiscard]] double Height() const noexcept { return valid ? max_y - min_y : 0.0; }
};

struct EntityHyperlink {
    std::string url;
    std::string description;
};

struct EntityInfo {
    std::uint64_t handle = 0;
    std::string type;
    std::uint64_t owner_handle = 0;
    std::uint64_t layer_handle = 0;

    std::string layer_name;

    std::uint16_t layer_color_index = 0;

    std::int16_t layer_line_weight_raw = -1;

    std::string layer_linetype_name;

    std::uint64_t linetype_handle = 0;

    std::string linetype_name;

    std::uint8_t ltype_flags = 0;

    std::vector<double> dash_pattern;
    std::uint16_t color_index = 256;

    std::uint32_t true_color = 0;

    bool has_true_color = false;

    double linetype_scale = 1.0;
    std::int16_t line_weight_raw = 0;
    std::uint8_t ent_mode = 0;

    bool is_erased = false;
    bool invisible = false;

    Point start{};
    Point end{};

    Point direction{};

    Point center{};
    double radius = 0.0;
    double start_angle = 0.0;
    double end_angle = 0.0;

    double axis_ratio = 1.0;

    std::string text;

    std::vector<EntityHyperlink> hyperlinks;

    double height = 0.0;

    std::int16_t shape_id = 0;
    double rotation = 0.0;

    double measurement = 0.0;

    double width = 0.0;

    bool closed = false;
    bool is_minsert = false;

    std::int16_t minsert_cols = 1;
    std::int16_t minsert_rows = 1;
    double minsert_col_spacing = 0.0;
    double minsert_row_spacing = 0.0;

    std::uint8_t text_h_align = 0;
    std::uint8_t text_v_align = 0;
    double text_line_gap = 1.0;

    std::string attrib_tag;
    std::string attrib_prompt;
    std::int16_t attrib_flags = 0;
    std::int16_t attrib_field_length = 0;

    std::int16_t attrib_lock_position = -1;

    std::int16_t attrib_locked_in_block = -1;

    std::int16_t attrib_mtext_type = -1;

    std::int16_t attrib_keep_duplicate = -1;

    double text_width_factor = 1.0;

    Point alignment_point{};

    std::uint64_t block_handle = 0;

    double scale_x = 1.0;
    double scale_y = 1.0;
    double scale_z = 1.0;

    double extrusion_z = 1.0;

    double thickness = 0.0;

    double elevation = 0.0;

    std::uint64_t block_host_handle = 0;

    std::int16_t inherited_line_weight_raw = -1;
    std::vector<double> inherited_dash_pattern;

    std::int16_t inherited_color_index = 0;

    bool has_inherited_true_color = false;
    std::uint32_t inherited_true_color = 0;

    std::vector<Point> vertices;

    std::int16_t hatch_style = 0;
    std::int16_t hatch_pattern_type = 0;
    std::uint32_t hatch_path_count = 0;
    bool hatch_associative = false;
    bool hatch_gradient = false;

    std::vector<std::vector<Point>> hatch_rings;
    std::vector<std::pair<Point, Point>> hatch_pattern_segments;

    std::vector<std::pair<double, std::uint32_t>> hatch_gradient_stops;

    std::int64_t mleader_leader_count = 0;
    std::int64_t mleader_vertex_count = 0;
    double mleader_scale = 1.0;
    double mleader_text_height = 0.0;
    double mleader_arrow_size = 0.0;
    double mleader_landing_gap = 0.0;
    double mleader_dogleg_length = 0.0;
    double mleader_scale_factor = 1.0;
    bool mleader_has_landing = false;
    bool mleader_has_dogleg = false;
    bool mleader_has_content = false;
    std::string mleader_content_type;
    bool mleader_captured = false;
    std::int64_t mleader_class_version = 0;

    struct MLeaderColorInfo {
        std::int16_t index = 0;
        std::uint32_t rgb = 0;
        std::string name;
        std::string book_name;
    };
    std::int64_t mleader_top_line_weight = 0;
    bool mleader_normal_reversed = false;
    bool mleader_neg_text_dir = false;
    double mleader_mtext_line_spacing_factor = 0.0;
    std::int64_t mleader_mtext_line_spacing_style = 0;
    std::int64_t mleader_mtext_alignment = 0;
    std::int64_t mleader_mtext_flow = 0;
    double mleader_bg_scale = 0.0;
    std::int64_t mleader_bg_transparency = 0;
    bool mleader_is_bg_fill = false;
    bool mleader_is_bg_mask_fill = false;
    std::int64_t mleader_col_type = 0;
    bool mleader_height_auto = false;
    double mleader_col_width = 0.0;
    double mleader_col_gutter = 0.0;
    bool mleader_col_flow_reversed = false;
    bool mleader_word_break = false;
    bool mleader_mtext_unknown_tail_bit = false;
    double mleader_block_rotation = 0.0;
    Point mleader_content_normal{};
    Point mleader_ctx_block_normal{};
    Point mleader_ctx_block_location{};
    std::vector<double> mleader_ctx_block_transform;
    Point mleader_base_point{};
    Point mleader_base_dir{};
    Point mleader_base_vert{};
    Point mleader_content_base{};
    Point mleader_content_location{};
    Point mleader_content_direction{};
    double mleader_content_width = 0.0;
    double mleader_content_height = 0.0;
    Point mleader_block_scale{};
    Point mleader_ctx_block_scale{};
    std::int64_t mleader_override_flags = 0;
    std::int64_t mleader_type_bs = 0;
    std::int64_t mleader_style_attachment = 0;
    bool mleader_is_annotative = false;
    bool mleader_has_text_frame = false;
    std::int64_t mleader_ipe_alignment = 0;
    std::int64_t mleader_justification = 0;
    std::int64_t mleader_attach_top = 0;
    std::int64_t mleader_attach_bottom = 0;
    bool mleader_is_text_extended = false;
    std::uint64_t mleader_content_style_handle_json = 0;
    std::int64_t mleader_ctx_text_left = 0;
    std::int64_t mleader_ctx_text_right = 0;
    std::int64_t mleader_ctx_text_angle_type = 0;
    std::int64_t mleader_ctx_text_top = 0;
    std::int64_t mleader_ctx_text_bottom = 0;
    std::int64_t mleader_ctx_text_alignment = 0;
    std::int64_t mleader_text_left = 0;
    std::int64_t mleader_text_right = 0;
    std::int64_t mleader_text_angle_type = 0;
    std::optional<MLeaderColorInfo> mleader_top_line_color;
    std::optional<MLeaderColorInfo> mleader_top_text_color;
    std::optional<MLeaderColorInfo> mleader_top_block_color;
    std::optional<MLeaderColorInfo> mleader_context_text_color;
    std::optional<MLeaderColorInfo> mleader_context_background_color;
    std::optional<MLeaderColorInfo> mleader_context_block_color;

    struct MLeaderLeaderLine {
        std::vector<Point> points;
        double arrow_size = 0.0;

        std::uint64_t ltype_handle = 0;

        std::string ltype_name;

        std::uint64_t arrow_handle = 0;

        std::string arrow_name;
    };

    struct MLeaderNode {
        std::vector<MLeaderLeaderLine> lines;
        bool has_landing = false;
        bool has_dogleg = false;
        Point dogleg_from{};
        Point dogleg_vector{};
        double dogleg_length = 0.0;
    };
    std::vector<MLeaderNode> mleader_nodes;

    std::vector<Point> mleader_flat_points;
    Point mleader_content_pos{};
    double mleader_content_rotation = 0.0;
    std::uint64_t mleader_content_style_handle = 0;
    std::uint64_t mleader_style_handle = 0;

    std::uint64_t mleader_line_type_handle = 0;

    std::string mleader_line_type_name;
    double mleader_style_arrow_size = 0.0;

    std::string mleader_content_font_file;
    std::string mleader_content_bigfont_file;

    std::optional<std::int64_t> acis_data_len = std::nullopt;
    std::vector<Point> acis_vertices;
    std::optional<bool> acis_unknown_bit = std::nullopt;

    bool acis_has_solid_history = false;

    double mline_scale = 0.0;
    std::int64_t mline_justification = 0;
    std::int64_t mline_flags = 0;
    std::int64_t mline_line_count = 0;
    std::uint64_t mline_style_handle = 0;

    std::uint64_t text_style_handle = 0;

    std::uint64_t dim_style_handle = 0;

    std::uint64_t dim_text_style_handle = 0;

    std::uint64_t dim_block_handle = 0;

    std::uint64_t table_style_handle = 0;

    std::uint64_t table_block_header_handle = 0;

    std::uint64_t material_handle = 0;

    std::uint64_t plot_style_handle = 0;

    std::uint64_t visual_style_handle = 0;

    std::string text_style_name;

    std::string dim_text_style_name;

    std::string dim_style_name;

    std::string table_style_name;

    std::string mline_style_name;

    std::string mleader_style_name;

    std::string mleader_content_style_name;

    std::string material_name;

    std::string plot_style_name;

    std::string visual_style_name;

    double dim_text_height = 0.0;

    std::int16_t dim_subtype = -1;

    double dim_line_rotation = 0.0;

    double dim_text_rotation = 0.0;

    bool dim_style_resolved = false;

    double dim_asz = 0.0;

    double dim_exo = 0.0;

    double dim_exe = 0.0;

    double dim_gap = 0.0;

    std::int32_t dimclrd = 0;
    std::int32_t dimclre = 0;
    std::int32_t dimclrt = 0;

    std::string style_font_file;
    std::string style_bigfont_file;
    double style_width_factor = 1.0;
    double style_oblique_angle = 0.0;
    std::vector<Point> mline_vertex_dirs;
    std::vector<Point> mline_vertex_miters;

    std::vector<std::vector<std::vector<double>>> mline_line_seg_params;
    std::vector<std::vector<std::vector<double>>> mline_line_area_params;

    struct TableCustomValue {
        std::string name;
        std::int32_t data_type = 0;
        std::int32_t value_flags = 0;
        std::int64_t long_value = 0;
        double double_value = 0.0;
        std::string text;
    };
    struct TableCellEdgeSlotInfo {
        bool present = false;
        std::int16_t value = 0;
    };
    struct TableCmcColorInfo {
        bool present = false;
        std::int16_t index = 0;
        std::uint32_t rgb = 0;
        std::string name;
        std::string book_name;
    };
    struct TableCellValue {
        std::int16_t type = 0;
        std::string text;
        std::string formatted_value;
        std::string tooltip;
        std::int32_t value_data_type = 0;
        std::int32_t value_format_flags = 0;
        std::int32_t value_unit_type = 0;
        std::vector<TableCustomValue> custom_data;

        std::int16_t edge_flags = 0;
        bool is_merged_value = false;
        bool is_auto_fit = false;
        std::int32_t merged_width = 1;
        std::int32_t merged_height = 1;
        double rotation = 0.0;
        double block_scale = 1.0;
        bool has_override = false;
        std::int32_t cell_flag_override = 0;
        std::int16_t virtual_edge_flag = 0;
        bool has_alignment = false;
        std::int32_t alignment = 0;
        bool has_text_height = false;
        double text_height = 0.0;
        std::uint64_t text_style_handle = 0;
        std::string text_style_name;
        bool has_bg_fill_none = false;
        bool bg_fill_none = false;
        TableCellEdgeSlotInfo edge_slots[8];
    };
    std::vector<double> table_col_widths;
    std::vector<double> table_row_heights;
    std::vector<TableCellValue> table_cells;

    std::int32_t table_columns = 0;
    std::int32_t table_rows = 0;
    std::uint32_t table_cell_count = 0;

    std::int32_t table_flag = 0;
    Point table_horiz_direction{};
    std::vector<std::int32_t> table_col_style_ids;
    std::vector<std::int32_t> table_row_style_ids;
    std::int16_t table_tail_unknown_bs = 0;
    std::int64_t table_head_version_slot = 0;
    struct TableBreakRowInfo { Point position{}; std::int32_t start = 0; std::int32_t end = 0; };
    std::vector<TableBreakRowInfo> table_break_rows;
    struct TableMergedCellInfo { std::int32_t top = 0, left = 0, bottom = 0, right = 0; };
    std::vector<TableMergedCellInfo> table_merged_cells;
    struct TableCellStyleInfo {
        std::int16_t margin_override_flags = 0;
        std::vector<double> margins;
        bool has_content_format = false;
        std::int64_t cell_alignment = 0;
        double text_height = 0.0;
    };
    std::optional<TableCellStyleInfo> table_base_cell_style;

    struct TableStyleOverrideInfo {
        std::int32_t flag = 0;
        bool has_title_suppressed = false; bool title_suppressed = false;
        bool has_flow_direction = false; std::int16_t flow_direction = 0;
        bool has_horz_cell_margin = false; double horz_cell_margin = 0.0;
        bool has_vert_cell_margin = false; double vert_cell_margin = 0.0;
        bool has_title_row_alignment = false; std::int16_t title_row_alignment = 0;
        bool has_header_row_alignment = false; std::int16_t header_row_alignment = 0;
        bool has_data_row_alignment = false; std::int16_t data_row_alignment = 0;
        bool has_title_row_height = false; double title_row_height = 0.0;
        bool has_header_row_height = false; double header_row_height = 0.0;
        bool has_data_row_height = false; double data_row_height = 0.0;
        bool has_title_fill_none = false; bool title_fill_none = false;
        bool has_header_fill_none = false; bool header_fill_none = false;
        bool has_data_fill_none = false; bool data_fill_none = false;
        TableCmcColorInfo title_row_color;
        TableCmcColorInfo header_row_color;
        TableCmcColorInfo data_row_color;
        TableCmcColorInfo title_fill_color;
        TableCmcColorInfo header_fill_color;
        TableCmcColorInfo data_fill_color;
    };
    std::optional<TableStyleOverrideInfo> table_style_override;

    std::int16_t wipeout_display_props = 0;
    std::int16_t wipeout_clip_boundary_type = 0;
    bool wipeout_clipping = false;
    std::uint8_t wipeout_brightness = 0;
    std::uint8_t wipeout_contrast = 0;
    std::uint8_t wipeout_fade = 0;
    bool wipeout_has_inline_handles = false;
    bool wipeout_degenerate = false;

    double constant_width = 0.0;
    double point_angle = 0.0;
    std::string name;
    bool has_attribs = false;
    bool solid_fill = false;
    bool pline_gen = false;
    std::int16_t text_attachment = 0;
    double rect_width = 0.0;
    double rect_height = 0.0;
    double line_spacing_style = 0.0;
    double line_spacing_factor = 1.0;
    std::int16_t mtext_flow_dir = 0;
    Point mtext_x_axis_dir{};
    double oblique_angle = 0.0;
    std::int16_t text_generation_flags = 0;
    std::int16_t horiz_mode = 0;
    std::int16_t vert_mode = 0;

    double leader_length = 0.0;
    std::int16_t ordinate_axis_flag = 0;
    std::int16_t dim_lspace_style = 0;
    double dim_lspace_factor = 0.0;
    std::uint8_t dim_text_flags = 0;
    Point dim_ins_scale{};
    Point dim_clone_ins_pt{};
    Point dim_text_mid{};
    Point dim_xline1{};
    Point dim_xline2{};
    Point dim_def_point{};
    Point dim_def_point2{};
    Point dim_line_point{};
    Point dim_center{};
    std::vector<Point> dim_points;
    std::string dim_subtype_name;
    std::string dim_user_text;

    std::vector<double> vertex_start_widths;
    std::vector<double> vertex_end_widths;
    std::vector<double> bulges;
    std::vector<Point> corners;
    std::vector<double> corner_zs;
    bool corner_z_is_zero = false;
    std::int16_t face_invis_flags = 0;
    std::int16_t curve_type = 0;
    double pline_start_width = 0.0;
    double pline_end_width = 0.0;

    std::int32_t spline_scenario = 0;
    std::int32_t spline_degree = 0;
    bool spline_nurbs = false;
    bool spline_rational = false;
    bool spline_closed = false;
    bool spline_periodic = false;
    std::int32_t spline_knot_param = 0;
    std::vector<double> spline_knots;
    std::vector<double> spline_ctrl_x;
    std::vector<double> spline_ctrl_y;
    std::vector<double> spline_weights;
    double spline_knot_tol = 0.0;
    double spline_ctrl_tol = 0.0;
    double spline_fit_tol = 0.0;
    std::vector<Point> spline_fit_points;
    Point spline_begin_tangent{};
    Point spline_end_tangent{};

    double hatch_gradient_angle = 0.0;
    double hatch_gradient_shift = 0.0;
    bool hatch_gradient_single_color = false;
    double hatch_gradient_tint = 0.0;
    std::int32_t hatch_gradient_color_count = 0;
    std::vector<std::int32_t> hatch_path_flags;
    struct HatchSplineSeg { int degree = 0; bool rational = false; bool periodic = false; };
    std::vector<HatchSplineSeg> hatch_splines;
    std::optional<double> hatch_pattern_angle;
    std::optional<double> hatch_pattern_scale;
    std::optional<bool> hatch_pattern_double;
    std::optional<double> hatch_pixel_size;
    struct HatchPatternLineInfo { double angle = 0.0; Point base_point{}; Point offset{}; std::vector<double> dashes; };
    std::vector<HatchPatternLineInfo> hatch_pattern_lines;
    std::vector<Point> hatch_seed_points;

    double vport_lens_length = 0.0;
    std::int16_t vport_circle_zoom = 0;
    std::int16_t vport_grid_major = -1;
    Point vport_snap_base{};
    Point vport_snap_unit{};
    Point vport_grid_unit{};
    std::int32_t vport_num_frozen_layers = 0;
    std::int32_t vport_status_flag = 0;
    std::string vport_style_sheet;
    std::uint8_t vport_render_mode = 0;
    bool vport_ucs_at_origin = false;
    bool vport_ucs_vp = false;
    Point vport_ucs_origin{};
    Point vport_ucs_x_dir{};
    Point vport_ucs_y_dir{};
    double vport_ucs_elevation = 0.0;
    std::int16_t vport_ucs_ortho_view = 0;
    std::int16_t vport_shade_plot_mode = -1;
    bool vport_has_lighting = false;
    bool vport_use_default_lights = false;
    std::int16_t vport_default_lighting_type = 0;
    double vport_brightness = 0.0;
    double vport_contrast = 0.0;
    std::int16_t vport_ambient_color_index = 0;
    std::string vport_ambient_name;
    std::string vport_ambient_book;
    Point vport_view_center{};
    double vport_view_size = 0.0;
    double vport_twist = 0.0;
    double vport_snap_angle = 0.0;
    Point vport_view_target{};
    Point vport_view_direction{};
    double vport_front_clip_z = 0.0;
    double vport_back_clip_z = 0.0;

    std::int16_t leader_annot_type = 0;
    std::int16_t leader_path_type = 0;
    double leader_box_height = 0.0;
    double leader_box_width = 0.0;
    Point leader_origin{};
    Point leader_extrusion{};
    Point leader_x_direction{};
    Point leader_insertion_offset{};
    Point leader_end_point_projection{};
    bool leader_hookline_dir = false;
    bool leader_arrowhead_on = false;
    std::int16_t leader_arrowhead_type = 0;
    bool leader_unknown_bit1 = false;
    bool leader_tail_unknown_bit4 = false;
    bool leader_tail_unknown_bit5 = false;

    double mtext_bg_fill_scale = 0.0;
    double mtext_bg_fill_trans = 0.0;

    double tol_dir_x = 0.0;
    double tol_dir_y = 0.0;
    double tol_dir_z = 0.0;

    [[nodiscard]] Bounds Extents() const;
};

struct LinetypeDashInfo {
    double length = 0;
    std::int16_t complex_shapecode = 0;
    double x_offset = 0;
    double y_offset = 0;
    double scale = 0;
    double rotation = 0;
    std::int16_t shape_flag = 0;
};

struct MLineStyleLineInfo {
    double offset = 0;
    std::int32_t color_index = 0;
    std::uint32_t color_rgb = 0;
    std::uint8_t color_flag = 0;
    std::int32_t lt_index = -1;
    std::uint64_t lt_handle = 0;
};

struct VportDetailsInfo {
    Point view_center{};
    Point view_target{};
    Point view_direction{};
    Point lower_left{};
    Point upper_right{};

    bool ucs_follow = false;
    bool fast_zoom = false;
    std::int32_t ucs_icon = 0;
    bool grid_mode = false;
    Point grid_unit{};

    bool snap_mode = false;
    bool snap_style = false;
    std::int32_t snap_isopair = 0;
    double snap_angle = 0.0;
    Point snap_base{};
    Point snap_unit{};

    bool ucs_at_origin = false;
    bool ucs_vp = false;
    Point ucs_origin{};
    Point ucs_x_dir{};
    Point ucs_y_dir{};
    double ucs_elevation = 0.0;
    std::int32_t ucs_ortho_view = 0;

    bool use_default_lights = false;
    std::int32_t default_lighting_type = 0;
    double brightness = 0.0;
    double contrast = 0.0;
    std::int32_t ambient_color_index = 0;
    std::uint32_t ambient_color_rgb = 0;
    std::uint8_t ambient_color_flag = 0;
};

struct TableObjectInfo {
    std::uint64_t handle = 0;
    std::string kind;
    std::int16_t type_code = 0;

    std::int64_t declared_entries = -1;
    std::vector<std::uint64_t> entries;
    std::vector<std::uint64_t> extra_refs;
    std::int32_t num_more_handles = -1;
    bool has_strings = false;
    bool closed = false;
    bool entries_closed = false;

    std::string name;
    bool has_color = false;
    std::int32_t color = 0;

    bool has_true_color = false;

    std::uint32_t true_color = 0;
    std::int32_t dxf70 = 0;
    bool frozen = false;
    bool off = false;
    bool frozen_in_new = false;

    bool render_visible = true;
    bool locked = false;
    std::optional<bool> plot_flag;
    std::optional<std::int32_t> line_weight_raw;
    bool xref_ref = false;
    std::int32_t xref_resolved = 0;
    bool xref_dep = false;

    std::uint64_t layer_ltype_handle = 0;

    std::string layer_linetype_name;

    std::uint64_t layer_plot_style_handle = 0;

    std::uint64_t layer_material_handle = 0;

    std::uint64_t layer_visual_style_handle = 0;

    std::string layer_plot_style_name;

    std::string layer_material_name;

    std::string layer_visual_style_name;

    bool anonymous = false;
    bool owned_resolved = false;
    std::vector<std::uint64_t> owned;
    std::int64_t num_inserts = -1;
    double base_x = 0, base_y = 0, base_z = 0;
    std::int64_t preview_size = -1;
    std::string description;

    double pattern_len = 0;
    std::uint8_t alignment = 0;
    int num_dashes = -1;
    std::vector<LinetypeDashInfo> dashes;
    bool has_text = false;

    std::string font_file;
    std::string bigfont_file;
    bool is_shape = false;
    bool is_vertical = false;
    double fixed_height = 0;
    double width_factor = 1.0;
    double oblique_angle = 0;
    std::int32_t generation = 0;
    double last_height = 0;

    std::string dimpost;
    std::string dimapost;
    double dimscale = 0;
    double dimasz = 0;
    double dimexo = 0;
    double dimexe = 0;
    double dimtxt = 0;
    double dimtsz = 0;
    double dimgap = 0;
    double dimlfac = 0;
    double dimtfac = 0;
    std::int32_t dimtad = 0;
    std::int32_t dimjust = 0;
    std::int32_t dimclrd = 0;
    std::int32_t dimclre = 0;
    std::int32_t dimclrt = 0;
    std::int32_t dimlwd = 0;
    std::int32_t dimlwe = 0;
    std::int32_t dimdec = 0;
    std::int32_t dimtdec = 0;
    bool dimtol = false;
    bool dimtih = false;
    bool dimtoh = false;
    bool dimtofl = false;
    bool dimsah = false;
    bool dimupt = false;
    bool dimfxlon = false;

    double dimdli = 0;
    double dimdle = 0;
    double dimfxl = 0;
    double dimjogang = 0;
    std::int32_t dimtfill = 0;
    std::int32_t dimtfillclr = 0;
    bool dimse1 = false;
    bool dimse2 = false;
    bool dimsd1 = false;
    bool dimsd2 = false;

    int dimarcsym = 0;

    double dimcen = 0;
    bool dimtix = false;

    bool dimsoxd = false;
    double dimtvp = 0;
    int dimatfit = 0;
    int dimtmove = 0;

    double dimrnd = 0;
    int dimlunit = 0;
    int dimfrac = 0;
    int dimdsep = 0;
    int dimadec = 0;
    int dimaunit = 0;
    int dimzin = 0;
    int dimazin = 0;

    bool dimalt = false;
    int dimaltu = 0;
    int dimaltd = 0;
    double dimaltf = 0;
    double dimaltrnd = 0;
    int dimaltz = 0;
    int dimalttd = 0;
    int dimalttz = 0;

    bool dimlim = false;
    double dimtp = 0;
    double dimtm = 0;
    int dimtolj = 0;
    int dimtzin = 0;

    bool dimtxtdirection = false;
    double dimaltmzf = 0;
    double dimmzf = 0;

    std::string printer_cfg_file;
    std::string paper_size;
    std::string canonical_media_name;
    std::string stylesheet;
    std::string layout_name;
    std::int32_t tab_order = 0;
    std::int32_t layout_flags = 0;
    double ext_min_x = 0, ext_min_y = 0, ext_min_z = 0;
    double ext_max_x = 0, ext_max_y = 0, ext_max_z = 0;
    std::int64_t num_viewports = -1;
    std::vector<std::uint64_t> layout_tail_refs;

    double view_size = 0;
    double view_width = 0;
    double aspect_ratio = 0;
    double view_twist = 0;
    double lens_length = 0;
    double front_clip_z = 0;
    double back_clip_z = 0;
    std::int32_t view_mode = 0;
    std::int32_t render_mode = 0;
    std::int32_t circle_zoom = 0;
    std::int32_t grid_flags = 0;
    std::int32_t grid_major = 0;
    bool has_r2007a_fields = false;
    std::int64_t xref_start_bit = -1;
    std::int64_t lights_anchor_bit = -1;
    std::uint64_t visual_style_handle = 0;
    VportDetailsInfo vport;

    std::int32_t mline_flag = 0;
    std::int32_t fill_color_index = 0;
    std::uint32_t fill_color_rgb = 0;
    std::uint8_t fill_color_flag = 0;
    double start_angle = 0;
    double end_angle = 0;
    std::vector<MLineStyleLineInfo> mline_lines;
};

struct TableStyleColorInfo {
    std::int16_t index = 0;
    std::uint32_t rgb = 0;
    std::uint8_t flag = 0;
};

struct TableStyleRowInfo {
    double text_height = 0.0;
    std::int32_t alignment = 0;
    std::int32_t data_type = 0;
    std::int32_t unit_type = 0;
    TableStyleColorInfo text_color{};
    TableStyleColorInfo fill_color{};
    bool has_background = false;
    std::array<std::int32_t, 6> border_line_weights{};
    std::array<TableStyleColorInfo, 6> border_colors{};
    std::array<bool, 6> border_visibilities{};
};

struct TableStyleContentFormatInfo {
    std::int32_t property_override_flags = 0;
    std::int32_t property_flags = 0;
    std::int32_t value_data_type = 0;
    std::int32_t value_unit_type = 0;
    std::string value_format_string;
    double rotation = 0.0;
    double block_scale = 0.0;
    std::int32_t cell_alignment = 0;
    TableStyleColorInfo content_color{};
    double text_height = 0.0;
    std::string value_style;
};

struct TableStyleBorderInfo {
    std::int32_t index_mask = 0;
    std::int32_t border_overrides = 0;
    std::int32_t border_type = 0;
    TableStyleColorInfo color{};
    std::int32_t line_weight = 0;
    std::int32_t border_line_type = 0;
    std::int32_t visible = 0;
    double double_line_spacing = 0.0;
};

struct TableStyleCellStyleInfo {
    std::int32_t type = 0;
    std::int16_t data_flags = 0;
    std::int32_t num_borders = 0;
    std::int32_t property_override_flags = 0;
    std::int32_t merge_flags = 0;
    TableStyleColorInfo background_color{};
    std::int32_t content_layout = 0;
    bool has_content_format = false;
    TableStyleContentFormatInfo content_format{};
    std::int16_t margin_override_flags = 0;
    std::vector<double> margins;
    std::vector<TableStyleBorderInfo> borders;
};

struct TableStyleOverrideInfo {
    std::int32_t bl3 = 0;
    TableStyleCellStyleInfo style{};
};

struct TableStyleInfo {
    std::uint64_t handle = 0;
    std::string name;
    std::string description;
    std::int32_t flags = 0;
    std::int32_t flow_direction = 0;
    double horizontal_cell_margin = 0.0;
    double vertical_cell_margin = 0.0;
    int captured_cell_styles = 0;
    bool closed = false;
    bool captured = false;
    bool values_committed = false;
    bool title_suppressed = false;
    bool header_suppressed = false;
    std::array<TableStyleRowInfo, 3> rows{};
    bool has_base_cell_style = false;
    TableStyleCellStyleInfo base_cell_style{};
    std::vector<TableStyleOverrideInfo> override_cell_styles;
};

struct CompanionStyleInfo {
    std::uint64_t handle = 0;
    std::string kind;
    std::string name;
};

struct BlockHeaderInfo {
    std::uint64_t handle = 0;
    std::string name;
    double base_x = 0.0;
    double base_y = 0.0;
    double base_z = 0.0;
    std::vector<std::uint64_t> owned;
    bool owned_resolved = false;
};

struct LayerFlagsPatch {
    std::optional<bool> frozen;
    std::optional<bool> off;
    std::optional<bool> frozen_in_new;
    std::optional<bool> locked;
    std::optional<bool> plot;
};

struct TextStyleFieldsPatch {
    std::optional<double> fixed_height;
    std::optional<double> width_factor;
    std::optional<double> oblique_angle;
    std::optional<bool> backwards;
    std::optional<bool> upside_down;
    std::optional<bool> is_vertical;
    std::optional<std::string> font_file;
    std::optional<std::string> bigfont_file;

    std::optional<std::string> name;
};

[[nodiscard]] bool ValidateLayerName(const std::string& name, std::string* reason = nullptr);

[[nodiscard]] std::uint32_t InkRgbOf(const EntityInfo& info, bool dark = false) noexcept;

[[nodiscard]] int EffectiveAciOf(const EntityInfo& info) noexcept;

[[nodiscard]] int StrokeWidthPxOf(const EntityInfo& info) noexcept;

[[nodiscard]] const std::vector<double>& DashPatternOf(const EntityInfo& info) noexcept;

enum class Result : std::uint8_t {
    kOk = 0,
    kFileNotFound = 1,
    kReadFailed = 2,
    kBadFormat = 3,
    kVersionNotSupported = 4,
};

[[nodiscard]] std::string_view ResultName(Result r) noexcept;

class Database {
public:
    ~Database();
    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;
    Database(Database&&) noexcept = delete;
    Database& operator=(Database&&) noexcept = delete;

    [[nodiscard]] static Result TryOpen(const std::string& path,
                                        std::unique_ptr<Database>& out) noexcept;

    [[nodiscard]] static std::unique_ptr<Database> Open(const std::string& path);

    [[nodiscard]] const std::string& FilePath() const noexcept;
    [[nodiscard]] std::uint64_t FileSize() const noexcept;
    [[nodiscard]] DwgVersion Version() const noexcept;
    [[nodiscard]] std::string VersionName() const;
    [[nodiscard]] bool IsSupportedVersion() const noexcept;

    [[nodiscard]] std::vector<std::string> Diagnostics() const;

    enum class DiagnosticLevel : std::uint8_t { kInfo = 0, kWarning = 1, kError = 2 };

    struct DiagnosticEntry {
        DiagnosticLevel level = DiagnosticLevel::kError;
        std::string text;
    };

    struct DiagnosticCounts {
        std::size_t errors = 0;
        std::size_t warnings = 0;
        std::size_t infos = 0;
    };

    [[nodiscard]] std::vector<DiagnosticEntry> DiagnosticEntries() const;

    [[nodiscard]] DiagnosticCounts DiagnosticSummary() const;

    [[nodiscard]] const std::vector<EntityInfo>& Entities() const;
    [[nodiscard]] std::size_t EntityCount() const;

    [[nodiscard]] std::optional<EntityInfo> FindEntity(std::uint64_t handle) const;

    [[nodiscard]] Bounds Extents() const;

    struct FrameInfo {
        std::uint64_t handle = 0;
        std::int16_t type_code = 0;
        std::uint32_t body_start = 0;
        std::uint32_t size_bytes = 0;
        bool from_rescan = false;

        std::string outcome;

        std::string reason;
    };

    [[nodiscard]] const std::vector<FrameInfo>& Frames() const;

    struct ArcAlignedTextInfo {
        std::uint64_t handle = 0;
        std::string text;
        double center_x = 0.0;
        double center_y = 0.0;
        double radius = 0.0;
        double height = 0.0;
        double start_angle = 0.0;
        std::string font_name;
        bool captured = false;
    };

    [[nodiscard]] const std::vector<ArcAlignedTextInfo>& ArcAlignedCaptures() const;

    [[nodiscard]] const std::vector<TableObjectInfo>& TableObjects() const;

    [[nodiscard]] const std::vector<TableStyleInfo>& TableStyles() const;

    [[nodiscard]] std::vector<CompanionStyleInfo> CompanionStyles() const;

    bool SetLayerFlags(std::uint64_t layer_handle, const LayerFlagsPatch& patch,
                       std::string* reason = nullptr);

    std::uint64_t CreateLayer(const std::string& name, std::string* reason = nullptr);

    bool DeleteLayer(std::uint64_t layer_handle, std::string* reason = nullptr);

    [[nodiscard]] std::size_t LayerReferenceCount(std::uint64_t layer_handle) const;

    bool RenameLayer(std::uint64_t layer_handle, const std::string& new_name,
                     std::string* reason = nullptr);

    bool RenameTableRecord(std::uint64_t handle, const std::string& new_name,
                           std::string* reason = nullptr);

    bool SetLayerColor(std::uint64_t layer_handle, int aci, std::string* reason = nullptr);

    bool SetLayerLinetype(std::uint64_t layer_handle, const std::string& linetype_name,
                          std::string* reason = nullptr);

    bool SetLayerLineweight(std::uint64_t layer_handle, int raw_code,
                            std::string* reason = nullptr);

    bool SetTextStyleFields(std::uint64_t style_handle, const TextStyleFieldsPatch& patch,
                            std::string* reason = nullptr);

    std::uint64_t CreateTextStyle(const std::string& name, std::string* reason = nullptr);

    bool DeleteTextStyle(std::uint64_t style_handle, std::string* reason = nullptr);

    [[nodiscard]] std::size_t TextStyleReferenceCount(std::uint64_t style_handle) const;

    std::uint64_t CreateLinetype(const std::string& name, const std::string& description,
                                 const std::vector<double>& dashes,
                                 std::string* reason = nullptr);

    bool ReplaceLinetype(std::uint64_t ltype_handle, const std::string& description,
                         const std::vector<double>& dashes, std::string* reason = nullptr);

    bool DeleteLinetype(std::uint64_t ltype_handle, std::string* reason = nullptr);

    [[nodiscard]] std::size_t LinetypeReferenceCount(std::uint64_t ltype_handle) const;

    std::size_t AddChangeListener(std::function<void()> listener);
    void RemoveChangeListener(std::size_t key);

    [[nodiscard]] std::uint64_t MutationCount() const noexcept;

    [[nodiscard]] const std::vector<BlockHeaderInfo>& BlockHeaders() const;

    [[nodiscard]] int PointMode() const;

    [[nodiscard]] double PointSize() const;

    [[nodiscard]] double LtScale() const;

    [[nodiscard]] double Celtscale() const;

    [[nodiscard]] bool PsltScale() const;

    [[nodiscard]] std::vector<std::string> HeaderVarNames() const;

    [[nodiscard]] std::string HeaderVarText(const std::string& name) const;

    [[nodiscard]] std::string ObjectTypeName(std::int16_t type_code) const;

    [[nodiscard]] int ObjectsSeen() const noexcept;
    [[nodiscard]] int ObjectsDecoded() const noexcept;
    [[nodiscard]] int ObjectErrors() const noexcept;

    struct SectionInfo {
        std::string name;
        std::uint32_t compressed_size = 0;
        std::uint32_t decompressed_size = 0;
        bool is_compressed = false;
    };
    [[nodiscard]] const std::vector<SectionInfo>& Sections() const;

    struct DrawingSummaryInfo {
        bool valid = false;
        std::string title;
        std::string subject;
        std::string author;
        std::string keywords;
        std::string comments;
        std::string last_saved_by;
        std::string revision_number;
        std::string hyperlink_base;
        std::uint32_t revision = 0;
        std::uint32_t total_editing_time_ms = 0;
        std::uint32_t created_julian_day = 0;
        std::uint32_t created_ms = 0;
        std::uint32_t modified_julian_day = 0;
        std::uint32_t modified_ms = 0;
        std::vector<std::pair<std::string, std::string>> custom_properties;
    };
    [[nodiscard]] DrawingSummaryInfo SummaryInfo() const;

    struct StringHit {
        std::int64_t offset = 0;
        std::string value;
        std::string kind;
    };

    struct ClassHit {
        std::string class_name;
        int count = 0;
    };

    [[nodiscard]] std::vector<StringHit> ExtractStrings(int max_length = 200) const;

    [[nodiscard]] std::vector<ClassHit> ScanObjectClasses() const;

    [[nodiscard]] bool HasPreviewBitmap() const;

    [[nodiscard]] std::optional<std::vector<std::uint8_t>> TryExtractPreview() const;

    struct AcisPayloadInfo {
        std::uint64_t handle = 0;
        std::string type;
        std::vector<std::uint8_t> data;
        std::vector<Point> vertices;
    };

    [[nodiscard]] std::vector<AcisPayloadInfo> AcisPayloads() const;

    struct EedAuditInfo {
        int sliced = 0;
        int chunks = 0;
        int unregistered = 0;
        int abandon = 0;
        int col_mtext = 0;
        int col_chunks = 0;
        int bb01 = 0;
        int bb00 = 0;
        int bb_signed_trap = 0;
        std::vector<std::string> col_handles;
        std::vector<std::string> abandon_lines;

        int objects_seen = 0;
        int objects_decoded = 0;
        int object_errors = 0;
        int records = 0;
        std::string version;
    };
    [[nodiscard]] EedAuditInfo EedAudit() const;

    class Impl;

    friend class Editor;

private:
    explicit Database(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

}
