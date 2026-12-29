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
