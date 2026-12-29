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
#include <cstddef>
#include <cstdint>

namespace dwg::core::objects::material_slots {

inline constexpr std::size_t kMapCount = 6;
inline constexpr std::size_t kHeaderStrings = 2;

inline constexpr const char* kMapNames[kMapCount] = {
    "diffuse", "specular", "reflection", "opacity", "bump", "refraction"};

using SourceTable = std::array<std::uint8_t, kMapCount>;

[[nodiscard]] inline std::size_t FilenameSlotCount(const SourceTable& sources) noexcept {
    std::size_t n = 0;
    for (const auto s : sources) {
        if (s == 1) ++n;
    }
    return n;
}

[[nodiscard]] inline std::size_t ExpectedStringCount(const SourceTable& sources) noexcept {
    return kHeaderStrings + FilenameSlotCount(sources);
}

}
