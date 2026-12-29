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

#include "dwg/core/model/entities/table.hpp"

namespace dwg::core {

struct TableGeometryBlock {
    double top_left_x = 0.0;
    double top_left_y = 0.0;
    double top_left_z = 0.0;
    double center_x = 0.0;
    double center_y = 0.0;
    double center_z = 0.0;
    double content_width = 0.0;
    double content_height = 0.0;
    double width = 0.0;
    double height = 0.0;
    std::int32_t unknown = 0;
};

struct TableGeometryCell {
    std::int32_t geom_data_flag = 0;
    double width_with_gap = 0.0;
    double height_with_gap = 0.0;
    std::vector<TableGeometryBlock> blocks;
};

struct TableContentAxis {
    std::string name;
    std::int32_t style_id = 0;
    double size = 0.0;
    std::vector<TableCell> cells;
};

class TableContent final : public Entity {
public:
    explicit TableContent(std::uint64_t handle = 0) noexcept
        : Entity(handle, EntityType::kTableContent) {}

    [[nodiscard]] Box3 Bounds() const override { return Box3{}; }
    [[nodiscard]] bool HitTest(const Vec3& , double ) const override {
        return false;
    }
    EditStatus Translate(const Vec3& ) override {
        return EditStatus::Fail("TableContent 是伴生对象，无几何可平移");
    }

    [[nodiscard]] const std::string& TableName() const noexcept { return table_name_; }
    void SetTableName(std::string v) { table_name_ = std::move(v); }
    [[nodiscard]] const std::string& Description() const noexcept { return description_; }
    void SetDescription(std::string v) { description_ = std::move(v); }

    [[nodiscard]] const std::vector<TableContentAxis>& Columns() const noexcept { return columns_; }
    std::vector<TableContentAxis>& MutableColumns() { return columns_; }
    [[nodiscard]] const std::vector<TableContentAxis>& Rows() const noexcept { return rows_; }
    std::vector<TableContentAxis>& MutableRows() { return rows_; }

    struct MergedRect {
        std::int32_t top = 0;
        std::int32_t left = 0;
        std::int32_t bottom = 0;
        std::int32_t right = 0;
    };
    [[nodiscard]] const std::vector<MergedRect>& MergedCells() const noexcept { return merged_; }
    std::vector<MergedRect>& MutableMergedCells() { return merged_; }

    [[nodiscard]] bool Closed() const noexcept { return closed_; }
    void SetClosed(bool v) noexcept { closed_ = v; }

    [[nodiscard]] bool HasMergedBlockAnchors() const noexcept { return has_merged_block_anchors_; }
    [[nodiscard]] std::int64_t MergedBlockStartBit() const noexcept { return merged_block_start_bit_; }
    [[nodiscard]] std::int64_t MergedBlockEndBit() const noexcept { return merged_block_end_bit_; }
    void SetMergedBlockAnchors(std::int64_t start, std::int64_t end) noexcept {
        has_merged_block_anchors_ = true;
        merged_block_start_bit_ = start;
        merged_block_end_bit_ = end;
    }

private:
    std::string table_name_;
    std::string description_;
    std::vector<TableContentAxis> columns_;
    std::vector<TableContentAxis> rows_;
    std::vector<MergedRect> merged_;
    bool closed_ = false;
    bool has_merged_block_anchors_ = false;
    std::int64_t merged_block_start_bit_ = 0;
    std::int64_t merged_block_end_bit_ = 0;
};

class TableGeometry final : public Entity {
public:
    explicit TableGeometry(std::uint64_t handle = 0) noexcept
        : Entity(handle, EntityType::kTableGeometry) {}

    [[nodiscard]] Box3 Bounds() const override { return Box3{}; }
    [[nodiscard]] bool HitTest(const Vec3& , double ) const override {
        return false;
    }
    EditStatus Translate(const Vec3& ) override {
        return EditStatus::Fail("TableGeometry 是伴生对象，无几何可平移");
    }

    [[nodiscard]] std::int32_t NumRows() const noexcept { return num_rows_; }
    [[nodiscard]] std::int32_t NumCols() const noexcept { return num_cols_; }
    void SetShape(std::int32_t rows, std::int32_t cols) noexcept {
        num_rows_ = rows;
        num_cols_ = cols;
    }
    [[nodiscard]] const std::vector<TableGeometryCell>& Cells() const noexcept { return cells_; }
    std::vector<TableGeometryCell>& MutableCells() { return cells_; }
    [[nodiscard]] bool HasStrings() const noexcept { return has_strings_; }
    void SetHasStrings(bool v) noexcept { has_strings_ = v; }

    [[nodiscard]] bool Closed() const noexcept { return closed_; }
    void SetClosed(bool v) noexcept { closed_ = v; }

private:
    std::int32_t num_rows_ = 0;
    std::int32_t num_cols_ = 0;
    std::vector<TableGeometryCell> cells_;
    bool has_strings_ = false;
    bool closed_ = false;
};

}
