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
#include <string>
#include <vector>

#include "dwg/core/version.hpp"

namespace dwg::core::objects {

enum class EntityStyleSlot : std::uint8_t {
    kTextStyle,
    kDimStyle,
    kTableStyle,
};

[[nodiscard]] std::optional<std::vector<std::uint8_t>> PatchEntityColorFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    std::int16_t color, std::string* reject_reason);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> PatchEntityLineWeightFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    std::int16_t raw, std::string* reject_reason);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> PatchEntityLinetypeFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    std::uint8_t ltype_flags, std::uint64_t ltype_handle, std::string* reject_reason);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> PatchEntityStyleHandleFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    EntityStyleSlot slot, std::uint64_t new_style_handle, std::string* reject_reason);

struct LayerRecordPatch {
    bool has_locked = false;
    bool locked = false;
    bool has_on = false;
    bool on = true;
    bool has_frozen = false;
    bool frozen = false;
    bool has_color = false;
    std::int16_t color = 0;
    bool has_ltype = false;
    std::uint64_t ltype_handle = 0;
};

[[nodiscard]] std::optional<std::vector<std::uint8_t>> PatchLayerRecordFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    const LayerRecordPatch& patch, std::string* reject_reason);

}
