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

struct TableRowShrinkPlan {
    std::int64_t ms_end_bit = 0;
    std::int64_t rl_bit = 0;
    std::int64_t rows_bl_bit = 0;
    std::int64_t rows_bl_end = 0;
    std::int64_t heights_bit = 0;
    std::int64_t heights_keep = 0;
    std::int64_t cells_bit = 0;
    std::int64_t cells_keep = 0;
    std::int64_t cells_end = 0;
    std::int64_t stream_bit = 0;
    std::int64_t grid_bit = 0;
    std::int64_t grid_keep = 0;
    std::int64_t frame_end_bit = 0;
    std::uint32_t rl = 0;
    std::uint32_t ms = 0;
    int ms_bytes = 2;
    int orig_rows = 0;
    int cols = 0;
    int target_rows = 0;
};

[[nodiscard]] bool PlanTableRowShrink(std::span<const std::uint8_t> frame, DwgVersion version,
                                      const Table& model, std::int64_t frame_start_bit,
                                      int target_rows, TableRowShrinkPlan* plan,
                                      std::string* why);

[[nodiscard]] bool BuildShrunkTableFrame(std::span<const std::uint8_t> frame, DwgVersion version,
                                         const Table& model, std::int64_t frame_start_bit,
                                         int target_rows, std::vector<std::uint8_t>* out,
                                         std::string* why);

struct TableRowRemovePlan {
    std::int64_t ms_end_bit = 0;
    std::int64_t rl_bit = 0;
    std::int64_t rows_bl_bit = 0;
    std::int64_t rows_bl_end = 0;
    std::int64_t heights_bit = 0;
    std::int64_t heights_keep1 = 0;
    std::int64_t heights_keep2 = 0;
    std::int64_t cells_bit = 0;
    std::int64_t cells_keep1 = 0;
    std::int64_t cells_keep2 = 0;
    std::int64_t cells_end = 0;
    std::int64_t stream_bit = 0;
    std::int64_t grid_bit = 0;
    std::int64_t grid_keep1 = 0;
    std::int64_t grid_keep2 = 0;
    std::int64_t refs_end = 0;
    std::int64_t frame_end_bit = 0;
    std::uint32_t rl = 0;
    std::uint32_t ms = 0;
    int ms_bytes = 2;
    int orig_rows = 0;
    int cols = 0;
    int at = 0;
    int count = 0;
    int target_rows = 0;
};

[[nodiscard]] bool PlanTableRowRemoveAt(std::span<const std::uint8_t> frame, DwgVersion version,
                                        const Table& model, std::int64_t frame_start_bit,
                                        int at, int count, TableRowRemovePlan* plan,
                                        std::string* why);

[[nodiscard]] bool BuildTableRowsRemovedFrame(std::span<const std::uint8_t> frame,
                                              DwgVersion version, const Table& model,
                                              std::int64_t frame_start_bit, int at, int count,
                                              std::vector<std::uint8_t>* out,
                                              std::string* why);

}
