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
#include <span>
#include <string>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/entity_common_section.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core {
class Diagnostics;
}

namespace dwg::core::objects {

struct TableCmcValue {
    std::int16_t index = 0;
    std::uint32_t rgb = 0;
    std::uint8_t flag = 0;
    std::string name;
    std::string book_name;
    bool name_trailing_nul = false;
    bool book_name_trailing_nul = false;
};

struct TableContentFormatValue {
    std::uint32_t property_override_flags = 0;
    std::uint32_t property_flags = 0;
    std::int32_t value_data_type = 0;
    std::int32_t value_unit_type = 0;
    std::string format_string;
    bool format_string_trailing_nul = false;
    double rotation = 0.0;
    double scale = 0.0;
    std::uint32_t alignment = 0;
    TableCmcValue content_color;
    double text_height = 0.0;
};

struct TableCellStyleBorderValue {
    std::uint32_t edge = 0;
    std::uint32_t overrides = 0;
    std::uint32_t border_type = 0;
    TableCmcValue color;
    std::uint32_t line_weight = 0;
    std::uint32_t is_invisible = 0;
    double double_line_spacing = 0.0;
};

struct TableCellStyleValue {
    std::uint32_t type = 0;
    std::int16_t data_flags = 0;
    std::uint32_t property_override_flags = 0;
    std::uint32_t merge_flags = 0;
    TableCmcValue background_color;
    std::uint32_t content_layout = 0;
    TableContentFormatValue content_format;
    std::int16_t margin_flags = 0;
    std::array<double, 6> margins{};
    std::vector<TableCellStyleBorderValue> borders;
};

struct TableCadValue {
    std::uint32_t format_flags = 0;
    std::int32_t data_type = 0;
    std::int64_t long_value = 0;
    double double_value = 0.0;
    std::vector<std::uint8_t> bytes;
    std::uint32_t point_count = 0;
    double px = 0.0, py = 0.0, pz = 0.0;
    std::int32_t unit = 0;
    std::string value_300;
    bool value_300_trailing_nul = false;
    std::string value_302;
    bool value_302_trailing_nul = false;
    std::uint32_t unknown_92 = 0;
};

struct TableCellThinValue {
    std::int16_t type = 0;
    std::uint8_t edge_flags = 0;
    bool is_merged = false;
    bool is_autofit = false;
    std::uint32_t merged_width = 0;
    std::uint32_t merged_height = 0;
    double rotation = 0.0;
    std::string text;
    bool text_trailing_nul = false;
    double block_scale = 0.0;
    bool has_atts = false;
    struct Att {
        int code = 0;
        std::uint64_t handle_value = 0;
        std::int16_t index = 0;
        std::string text;
        bool text_trailing_nul = false;
    };
    std::vector<Att> atts;
    bool has_override = false;
    std::uint32_t override_flags = 0;
    std::uint8_t virtual_edge = 0;
    std::int16_t alignment = 0;
    bool bg_fill_none = false;
    TableCmcValue bg_color;
    TableCmcValue content_color;
    double text_height = 0.0;
    TableCmcValue top_color;
    std::int16_t top_lw = 0;
    std::int16_t top_vis = 0;
    TableCmcValue right_color;
    std::int16_t right_lw = 0;
    std::int16_t right_vis = 0;
    TableCmcValue bottom_color;
    std::int16_t bottom_lw = 0;
    std::int16_t bottom_vis = 0;
    TableCmcValue left_color;
    std::int16_t left_lw = 0;
    std::int16_t left_vis = 0;
    TableCadValue value;
};

struct TableCellContentValue {
    std::int32_t content_type = 0;
    TableCadValue value;
    struct Attr {
        std::string value;
        bool value_trailing_nul = false;
        std::uint32_t index = 0;
    };
    std::vector<Attr> attrs;
    std::int16_t content_format_flag = 0;
    TableContentFormatValue content_format;
};

struct TableCustomItemValue {
    std::string name;
    bool name_trailing_nul = false;
    TableCadValue value;
};

struct TableCellThickValue {
    std::uint32_t state_flags = 0;
    std::string tooltip;
    bool tooltip_trailing_nul = false;
    std::uint32_t custom_data = 0;
    std::vector<TableCustomItemValue> custom_items;
    std::uint32_t link_flag = 0;
    std::uint32_t link_rows = 0;
    std::uint32_t link_cols = 0;
    std::uint32_t link_unknown = 0;
    std::vector<TableCellContentValue> contents;
    TableCellStyleValue cell_style;
    std::uint32_t style_id = 0;
    std::uint32_t geom_flag = 0;
    std::uint32_t geom_data_flag = 0;
    double geom_width_w_gap = 0.0;
    double geom_height_w_gap = 0.0;
    struct GeomItem {
        double dtl_x = 0, dtl_y = 0, dtl_z = 0;
        double dc_x = 0, dc_y = 0, dc_z = 0;
        double content_width = 0, content_height = 0;
        double width = 0, height = 0;
        std::uint32_t unknown = 0;
    };
    std::vector<GeomItem> geom_items;
};

struct TableThinBody {
    std::int16_t table_flag = 0;
    double horiz_x = 0, horiz_y = 0, horiz_z = 0;
    std::int32_t cols = 0;
    std::int32_t rows = 0;
    std::vector<double> col_widths;
    std::vector<double> row_heights;
    std::vector<TableCellThinValue> cells;
    bool has_override = false;
    std::uint32_t override_flags = 0;
    bool title_suppressed = false;
    std::int16_t flow_direction = 0;
    double horz_margin = 0.0;
    double vert_margin = 0.0;
    TableCmcValue title_color;
    TableCmcValue header_color;
    TableCmcValue data_color;
    bool title_fill_none = false;
    bool header_fill_none = false;
    bool data_fill_none = false;
    TableCmcValue title_fill;
    TableCmcValue header_fill;
    TableCmcValue data_fill;
    std::int16_t title_align = 0;
    std::int16_t header_align = 0;
    std::int16_t data_align = 0;
    double title_h = 0.0;
    double header_h = 0.0;
    double data_h = 0.0;
    struct BorderGroup {
        bool present = false;
        std::uint32_t flags = 0;
        std::vector<TableCmcValue> colors;
        std::vector<std::int16_t> values;
    };
    BorderGroup border_groups[3];
};

struct TableThickBody {
    std::uint8_t unknown_rc = 0;
    std::uint32_t unknown_bl = 0;
    std::int64_t head_slot = 0;
    std::string table_name;
    bool table_name_trailing_nul = false;
    std::string description;
    bool description_trailing_nul = false;
    struct Column {
        std::string name;
        bool name_trailing_nul = false;
        std::uint32_t custom_data = 0;
        std::vector<TableCustomItemValue> custom_items;
        TableCellStyleValue style;
        std::uint32_t style_id = 0;
        double width = 0.0;
    };
    std::vector<Column> columns;
    struct Row {
        std::vector<TableCellThickValue> cells;
        std::uint32_t custom_data = 0;
        std::vector<TableCustomItemValue> custom_items;
        TableCellStyleValue style;
        std::uint32_t style_id = 0;
        double height = 0.0;
    };
    std::vector<Row> rows;
    std::uint32_t num_field_refs = 0;
    TableCellStyleValue base_style;
    struct MergedRect {
        std::uint32_t top = 0, left = 0, bottom = 0, right = 0;
    };
    std::vector<MergedRect> merged;
    std::int16_t tail_unknown_bs = 0;
    double horiz_x = 0, horiz_y = 0, horiz_z = 0;
    std::int32_t has_break_data = 0;
    std::uint32_t break_flag = 0;
    std::uint32_t break_flow_direction = 0;
    double break_spacing = 0.0;
    std::uint32_t break_unknown1 = 0;
    std::uint32_t break_unknown2 = 0;
    struct BreakHeight {
        double px = 0, py = 0, pz = 0;
        double height = 0.0;
        std::uint32_t flag = 0;
    };
    std::vector<BreakHeight> break_heights;
    struct BreakRow {
        double px = 0, py = 0, pz = 0;
        std::uint32_t start = 0;
        std::uint32_t end = 0;
    };
    std::vector<BreakRow> break_rows;
};

struct TableGeometryValue {
    bool thick_form = false;
    bool r2007_plus = false;
    bool r2013_plus = false;
    bool has_string_region = false;

    double ins_x = 0, ins_y = 0, ins_z = 0;
    std::uint8_t scale_flag = 3;
    double scale_x = 1.0, scale_y = 1.0, scale_z = 1.0;
    bool rotation_is_zero = false;
    double rotation = 0.0;
    bool normal_default_flag = false;
    double normal_x = 0, normal_y = 0, normal_z = 1;
    bool has_attribs = false;
    std::uint32_t num_owned = 0;

    TableThinBody thin;
    TableThickBody thick;
};

[[nodiscard]] bool TryParseTableFrame(io::BitReader& br, DwgVersion version,
                                      TableGeometryValue* out);

[[nodiscard]] bool ConvertTableThickToThin(const TableGeometryValue& src, DwgVersion dst,
                                           TableGeometryValue* out, std::string* why);

[[nodiscard]] bool ConvertTableThinToThick(const TableGeometryValue& src, DwgVersion dst,
                                           TableGeometryValue* out, std::string* why);

[[nodiscard]] bool WriteTableUpHandleStream(std::span<const std::uint8_t> data,
                                            std::size_t ms_start,
                                            const EntityCommonSection& sec, DwgVersion src,
                                            DwgVersion dst, std::int16_t type_code,
                                            std::int32_t cols, std::int32_t rows,
                                            const std::vector<bool>& cell_has_content,
                                            io::BitWriter& w, std::string* why);

[[nodiscard]] bool WriteTableDownHandleStream(std::span<const std::uint8_t> data,
                                              std::size_t ms_start,
                                              const EntityCommonSection& sec, DwgVersion src,
                                              DwgVersion dst, std::int16_t type_code,
                                              std::int32_t cols, std::int32_t rows,
                                              io::BitWriter& w, std::string* why);

[[nodiscard]] bool WriteTableFrame(io::BitWriter& w, DwgVersion version,
                                   const TableGeometryValue& g,
                                   Diagnostics* diags = nullptr);

[[nodiscard]] bool ProjectThickToThin(const TableGeometryValue& src, DwgVersion dst_version,
                                      TableGeometryValue* out, Diagnostics* diags = nullptr);

}
