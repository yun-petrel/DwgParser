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

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/version.hpp"

namespace dwg::core::objects {

struct LayerAdditionFrame {
    std::uint64_t handle = 0;
    std::vector<std::uint8_t> bytes;
};

[[nodiscard]] std::optional<LayerAdditionFrame> BuildLayerRecordFrame(
    DwgVersion version, std::uint64_t handle, const std::string& name,
    std::int16_t color, std::uint64_t ltype_handle, std::uint64_t control_handle,
    std::span<const std::uint8_t> objects, std::size_t template_ms_start,
    std::string* why);

struct LayerControlEntryDelta {
    std::vector<std::uint64_t> add;
    std::vector<std::uint64_t> remove;
};

[[nodiscard]] std::optional<std::vector<std::uint8_t>> PatchLayerControlEntries(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    const LayerControlEntryDelta& delta, std::string* why);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> PatchBlockControlRemoveEntries(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    const std::vector<std::uint64_t>& remove_handles, std::string* why);

}
