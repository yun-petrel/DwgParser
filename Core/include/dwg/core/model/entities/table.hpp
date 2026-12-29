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
#include <optional>
#include <string>
#include <vector>

#include "dwg/core/model/entity.hpp"
#include "dwg/core/model/entity_visitor.hpp"

namespace dwg::core {

struct TableCustomItem {
    std::string name;
    std::int32_t data_type = 0;
    std::int32_t value_flags = 0;
    std::int64_t long_value = 0;
    double double_value = 0.0;
    std::string text;
};

struct TableMergedCell {
    std::int32_t top_row = 0;
    std::int32_t left_col = 0;
    std::int32_t bottom_row = 0;
    std::int32_t right_col = 0;
};

struct TableBreakRow {
    Vec3 position{};
    std::int32_t start = 0;
    std::int32_t end = 0;
};

struct TableCellStyleCapture {
    std::int16_t margin_override_flags = 0;
    std::vector<double> margins;
    bool has_content_format = false;
    std::int64_t cell_alignment = 0;
    double text_height = 0.0;
};

struct TableCellEdgeSlot {
    bool present = false;
    std::int16_t value = 0;
};

struct TableCell {
    std::int16_t type = 0;
    std::string text;
    std::string tooltip;
    std::int32_t value_data_type = 0;
    std::int32_t value_format_flags = 0;
    std::int32_t value_unit_type = 0;

    std::int64_t long_placeholder = 0;
    double double_placeholder = 0.0;
    std::vector<TableCustomItem> custom_data;

    bool has_text_style_slot = false;

    std::uint64_t text_style_handle = 0;

    std::vector<std::uint64_t> attr_def_handles;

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
    bool has_bg_fill_none = false;
    bool bg_fill_none = false;
    TableCellEdgeSlot edge_slots[8];
    std::string formatted_value;

    std::int64_t is_merged_bit = -1;
    std::int64_t merged_width_bit = -1;
    std::int64_t merged_height_bit = -1;
    std::int64_t bg_fill_none_bit = -1;
    std::int64_t alignment_bit = -1;
    std::int64_t text_height_bit = -1;
    bool has_bg_color = false;

    std::int64_t rows_bl_bit = -1;
    std::int64_t row_heights_bit = -1;
    std::int64_t cells_bit = -1;
    std::int64_t cells_end_bit = -1;
    std::int64_t handle_axis_bit = -1;
    std::int64_t handle_stream_bit = -1;
};

struct TableCmcColorCapture {
    bool present = false;
    std::int16_t index = 0;
    std::uint32_t rgb = 0;
    std::string name;
    std::string book_name;
};

struct TableStyleOverrideCapture {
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
    TableCmcColorCapture title_row_color;
    TableCmcColorCapture header_row_color;
    TableCmcColorCapture data_row_color;
    TableCmcColorCapture title_fill_color;
    TableCmcColorCapture header_fill_color;
    TableCmcColorCapture data_fill_color;
};

struct TableCompanionLink {
    bool bound = false;
    std::uint64_t xrecord_handle = 0;
    std::uint64_t content_handle = 0;
    std::uint64_t geometry_handle = 0;
    std::string fail_reason;
    std::string fail_detail;
};

class Table final : public Entity {
public:
    explicit Table(EntityHandle handle = 0) noexcept : Entity(handle, EntityType::kTable) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] GeometryKind GeometryKindOf() const noexcept override {
        return GeometryKind::kTable;
    }

    [[nodiscard]] Vec2 Position() const noexcept { return position_; }
    void SetPosition(const Vec2& v) { position_ = v; MarkModelEdited(); }
    [[nodiscard]] double Elevation() const noexcept { return elevation_; }
    void SetElevation(double v) { elevation_ = v; MarkModelEdited(); }
    [[nodiscard]] double Rotation() const noexcept { return rotation_; }
    void SetRotation(double v) { rotation_ = v; MarkModelEdited(); }
    [[nodiscard]] Vec3 Scale() const noexcept { return scale_; }
    void SetScale(const Vec3& v) { scale_ = v; MarkModelEdited(); }

    [[nodiscard]] const std::string& TableName() const noexcept { return name_; }
    void SetTableName(std::string v) { name_ = std::move(v); MarkModelEdited(); }
    [[nodiscard]] const std::string& Description() const noexcept { return description_; }
    void SetDescription(std::string v) { description_ = std::move(v); MarkModelEdited(); }
    [[nodiscard]] std::int16_t Rows() const noexcept { return rows_; }
    [[nodiscard]] std::int16_t Columns() const noexcept { return columns_; }
    void SetShape(std::int16_t cols, std::int16_t rows) {
        columns_ = cols;
        rows_ = rows;
        MarkModelEdited();
    }
    [[nodiscard]] const std::vector<double>& ColWidths() const noexcept { return col_widths_; }
    std::vector<double>& MutableColWidths() { return col_widths_; }
    [[nodiscard]] const std::vector<double>& RowHeights() const noexcept { return row_heights_; }
    std::vector<double>& MutableRowHeights() { return row_heights_; }
    [[nodiscard]] Vec2 HorizDirection() const noexcept { return horiz_dir_; }
    void SetHorizDirection(const Vec2& v) { horiz_dir_ = v; MarkModelEdited(); }
    [[nodiscard]] std::int16_t TailUnknownBs() const noexcept { return tail_unknown_bs_; }
    void SetTailUnknownBs(std::int16_t v) { tail_unknown_bs_ = v; MarkModelEdited(); }
    [[nodiscard]] std::int64_t HeadVersionSlot() const noexcept { return head_version_slot_; }
    void SetHeadVersionSlot(std::int64_t v) { head_version_slot_ = v; MarkModelEdited(); }
    [[nodiscard]] std::int32_t TableFlag() const noexcept { return table_flag_; }
    void SetTableFlag(std::int32_t v) { table_flag_ = v; MarkModelEdited(); }

    [[nodiscard]] const std::vector<std::int32_t>& ColStyleIds() const noexcept { return col_style_ids_; }
    std::vector<std::int32_t>& MutableColStyleIds() { return col_style_ids_; }
    [[nodiscard]] const std::vector<std::int32_t>& RowStyleIds() const noexcept { return row_style_ids_; }
    std::vector<std::int32_t>& MutableRowStyleIds() { return row_style_ids_; }
    [[nodiscard]] const std::vector<TableMergedCell>& MergedCells() const noexcept { return merged_cells_; }
    std::vector<TableMergedCell>& MutableMergedCells() { return merged_cells_; }
    [[nodiscard]] const std::vector<TableBreakRow>& BreakRows() const noexcept { return break_rows_; }
    std::vector<TableBreakRow>& MutableBreakRows() { return break_rows_; }

    [[nodiscard]] const TableCellStyleCapture& BaseCellStyle() const noexcept { return base_cell_style_; }
    TableCellStyleCapture& MutableBaseCellStyle() { return base_cell_style_; }

    [[nodiscard]] const std::vector<TableCell>& Cells() const noexcept { return cells_; }
    std::vector<TableCell>& MutableCells() { return cells_; }

    [[nodiscard]] std::int64_t RowsBlBit() const noexcept { return rows_bl_bit_; }
    [[nodiscard]] std::int64_t RowHeightsBit() const noexcept { return row_heights_bit_; }
    [[nodiscard]] std::int64_t CellsBit() const noexcept { return cells_bit_; }
    [[nodiscard]] std::int64_t CellsEndBit() const noexcept { return cells_end_bit_; }
    [[nodiscard]] std::int64_t HandleAxisBit() const noexcept { return handle_axis_bit_; }
    [[nodiscard]] std::int64_t HandleStreamBit() const noexcept { return handle_stream_bit_; }

    [[nodiscard]] std::int64_t ColsBlBit() const noexcept { return cols_bl_bit_; }
    void SetRowShrinkAnchors(std::int64_t rows_bl, std::int64_t row_heights, std::int64_t cells,
                             std::int64_t cells_end, std::int64_t axis, std::int64_t stream) {
        rows_bl_bit_ = rows_bl;
        row_heights_bit_ = row_heights;
        cells_bit_ = cells;
        cells_end_bit_ = cells_end;
        handle_axis_bit_ = axis;
        handle_stream_bit_ = stream;
    }
    void SetColsBlBit(std::int64_t cols_bl) { cols_bl_bit_ = cols_bl; }

    [[nodiscard]] const std::vector<std::int64_t>& CellStartBits() const noexcept {
        return cell_start_bits_;
    }
    void SetCellStartBits(std::vector<std::int64_t> bits) { cell_start_bits_ = std::move(bits); }

    [[nodiscard]] const std::optional<TableStyleOverrideCapture>& StyleOverride() const noexcept {
        return style_override_;
    }
    void SetStyleOverride(TableStyleOverrideCapture v) {
        style_override_ = std::move(v);
        MarkModelEdited();
    }

    [[nodiscard]] EntityHandle BlockHeaderHandle() const noexcept { return block_header_handle_; }
    void SetBlockHeaderHandle(EntityHandle h) { block_header_handle_ = h; MarkModelEdited(); }

    [[nodiscard]] EntityHandle TableStyleHandle() const noexcept { return table_style_handle_; }
    void SetTableStyleHandle(EntityHandle h) { table_style_handle_ = h; MarkModelEdited(); }

    [[nodiscard]] EntityHandle XdicHandle() const noexcept { return xdic_handle_; }
    void SetXdicHandle(EntityHandle h) { xdic_handle_ = h; }

    [[nodiscard]] bool HasXdicSlot() const noexcept { return has_xdic_slot_; }
    void SetHasXdicSlot(bool v) { has_xdic_slot_ = v; }
    [[nodiscard]] const TableCompanionLink& Companion() const noexcept { return companion_; }
    void SetCompanion(TableCompanionLink link) { companion_ = std::move(link); }

    [[nodiscard]] Box3 Bounds() const override;
    [[nodiscard]] bool HitTest(const Vec3& point, double tolerance) const override;
    [[nodiscard]] std::vector<Grip> Grips() const override;
    EditStatus MoveGrip(std::uint32_t index, const Vec3& to) override;
    EditStatus Translate(const Vec3& delta) override;
    EditStatus Transform(const Matrix2d& m) override;
    [[nodiscard]] std::vector<edit::PropertyRow> CustomProperties() const override;
    EditStatus Apply(const edit::EditCommand& command) override;
    [[nodiscard]] std::string Describe() const override;

private:
    Vec2 position_{};
    double elevation_ = 0.0;
    double rotation_ = 0.0;
    Vec3 scale_{1.0, 1.0, 1.0};
    std::string name_;
    std::string description_;
    std::int16_t columns_ = 0;
    std::int16_t rows_ = 0;
    std::vector<double> col_widths_;
    std::vector<double> row_heights_;
    Vec2 horiz_dir_{1.0, 0.0};
    std::int16_t tail_unknown_bs_ = 0;
    std::int64_t head_version_slot_ = 0;
    std::int32_t table_flag_ = 0;
    std::vector<std::int32_t> col_style_ids_;
    std::vector<std::int32_t> row_style_ids_;
    std::vector<TableMergedCell> merged_cells_;
    std::vector<TableBreakRow> break_rows_;
    TableCellStyleCapture base_cell_style_;
    std::optional<TableStyleOverrideCapture> style_override_;
    std::vector<TableCell> cells_;
    std::int64_t rows_bl_bit_ = -1;
    std::int64_t row_heights_bit_ = -1;
    std::int64_t cells_bit_ = -1;
    std::int64_t cells_end_bit_ = -1;
    std::int64_t handle_axis_bit_ = -1;
    std::int64_t handle_stream_bit_ = -1;
    std::int64_t cols_bl_bit_ = -1;
    std::vector<std::int64_t> cell_start_bits_;
    EntityHandle block_header_handle_ = 0;
    EntityHandle table_style_handle_ = 0;
    EntityHandle xdic_handle_ = 0;
    bool has_xdic_slot_ = false;
    TableCompanionLink companion_;
};

}
