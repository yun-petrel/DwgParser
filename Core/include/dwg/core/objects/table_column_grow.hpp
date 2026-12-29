#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/version.hpp"

namespace dwg::core {
class Table;
}

namespace dwg::core::objects {

struct TableColumnAnchorExtend {
    std::size_t cell = 0;
    std::int64_t mw_bit = 0;
    std::int64_t mw_end = 0;
    std::int32_t new_width = 0;
    int row = 0;
    int col = 0;
    int width = 1;
    int height = 1;
};

struct TableColumnInsertPlan {
    std::int64_t ms_end_bit = 0;
    std::int64_t rl_bit = 0;
    std::int64_t cols_bl_bit = 0;
    std::int64_t cols_bl_end = 0;
    std::int64_t rows_bl_bit = 0;
    std::int64_t rows_bl_end = 0;
    std::int64_t widths_at = 0;
    std::int64_t ref_start = 0;
    std::int64_t ref_end = 0;
    std::int64_t heights_bit = 0;
    std::int64_t cells_bit = 0;
    std::int64_t cells_end = 0;
    std::int64_t stream_bit = 0;
    std::int64_t axis_bit = 0;
    std::int64_t grid_bit = 0;
    std::int64_t refs_end = 0;
    std::int64_t frame_end_bit = 0;
    std::uint32_t rl = 0;
    std::uint32_t ms = 0;
    int ms_bytes = 2;
    int orig_cols = 0;
    int orig_rows = 0;
    int at = 0;
    int count = 0;
    int target_cols = 0;
    std::vector<TableColumnAnchorExtend> anchors;
};

[[nodiscard]] bool PlanTableColumnInsert(std::span<const std::uint8_t> frame,
                                         DwgVersion version, const Table& model,
                                         std::int64_t frame_start_bit, int at, int count,
                                         TableColumnInsertPlan* plan, std::string* why);

[[nodiscard]] bool BuildGrownTableColumnsFrame(std::span<const std::uint8_t> frame,
                                               DwgVersion version, const Table& model,
                                               std::int64_t frame_start_bit, int at, int count,
                                               std::vector<std::uint8_t>* out,
                                               std::string* why);

}
