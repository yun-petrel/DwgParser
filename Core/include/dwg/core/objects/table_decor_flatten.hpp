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
#include <set>
#include <span>
#include <string>
#include <vector>

namespace dwg::core::objects {

struct TableDecorCell {
    std::int64_t is_merged_bit = -1;
    std::int64_t merged_width_bit = -1;
    std::int64_t merged_height_bit = -1;
    std::int64_t bg_fill_none_bit = -1;
    std::int64_t alignment_bit = -1;
    std::int64_t text_height_bit = -1;
    bool has_bg_color = false;

    bool is_merged_value = false;
    std::int32_t merged_width = 1;
    std::int32_t merged_height = 1;
    bool has_bg_fill_none = false;
    bool bg_fill_none = false;
    std::int32_t alignment = 0;
    double text_height = 0.0;
};

struct TableDecorCapture {
    int columns = 0;
    std::vector<TableDecorCell> cells;
    bool title_suppressed = false;
    std::int32_t title_row_alignment = 0;
    std::int32_t header_row_alignment = 0;
    std::int32_t data_row_alignment = 0;
};

using TableMergeRect = std::array<std::int32_t, 4>;

[[nodiscard]] bool TryFlattenTableDecor(
    std::span<const std::uint8_t> frame, std::int64_t frame_start_bit,
    const TableDecorCapture& cap, const std::set<TableMergeRect>* preserve_merges,
    bool flatten_cell_text, std::vector<std::uint8_t>* out, std::string* why);

[[nodiscard]] bool TryFlattenTableContent(
    std::span<const std::uint8_t> frame, std::int64_t frame_start_bit,
    const std::vector<TableMergeRect>& merged, std::int64_t block_start_bit,
    std::int64_t block_end_bit, const std::set<TableMergeRect>* preserve_merges,
    std::vector<std::uint8_t>* out, std::string* why);

}
