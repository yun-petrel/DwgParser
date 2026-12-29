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
#include <utility>
#include <vector>

#include "dwg/core/format/build_sections.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::format {

inline constexpr std::array<std::uint8_t, 20> kR2004SecondTail{
    0xF8, 0x46, 0x6A, 0x04, 0x96, 0x73, 0x0E, 0xD9, 0x16, 0x2F,
    0x67, 0x68, 0xD4, 0xF7, 0x4A, 0x4A, 0xD0, 0x57, 0x68, 0x76};

std::vector<std::uint8_t> BuildR2004HeaderTemplate(DwgVersion target);

int AddMissingR2004InfoSections(std::vector<BuildSection>& sections);

struct NodDictionaryHandles {
    std::uint64_t color = 0;
    std::uint64_t material = 0;
};

[[nodiscard]] NodDictionaryHandles FindNodSubDictionaryHandles(
    std::span<const std::uint8_t> objects,
    std::span<const std::pair<std::uint64_t, std::uint32_t>> handle_pairs,
    DwgVersion source);

}
