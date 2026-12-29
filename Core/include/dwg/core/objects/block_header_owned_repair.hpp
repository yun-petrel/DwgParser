#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "dwg/core/diagnostics.hpp"

namespace dwg::core::objects {

struct OwnedRemovedRef {
    std::uint32_t index = 0;
    std::uint32_t first_index = 0;
    std::uint64_t handle = 0;
};

struct BlockOwnedRepairRecord {
    std::uint64_t handle = 0;
    std::int32_t num_owned_before = 0;
    std::int32_t num_owned_after = 0;
    std::size_t bytes_before = 0;
    std::size_t bytes_after = 0;
    std::vector<OwnedRemovedRef> removed;
};

struct BlockOwnedRepairResult {
    bool changed = false;
    int duplicates_removed = 0;
    int frames_scanned = 0;
    std::vector<BlockOwnedRepairRecord> frames;
    std::vector<std::uint8_t> bytes;
};

[[nodiscard]] std::optional<BlockOwnedRepairResult> RepairBlockOwnedDuplicates(
    std::span<const std::uint8_t> source, Diagnostics& diags);

}
