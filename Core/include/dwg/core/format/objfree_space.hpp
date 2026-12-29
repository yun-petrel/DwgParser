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
#include <span>
#include <vector>

namespace dwg::core::format {

struct ObjFreeSpace53Fields {
    std::uint64_t numhandles = 0;
    std::uint32_t td_lo = 0;
    std::uint32_t td_hi = 0;
};

[[nodiscard]] ObjFreeSpace53Fields ReadObjFreeSpace53Fields(
    std::span<const std::uint8_t> section);

[[nodiscard]] std::vector<std::uint8_t> BuildObjFreeSpace89(
    const ObjFreeSpace53Fields& fields);

[[nodiscard]] std::vector<std::uint8_t> DowngradeObjFreeSpace89To53(
    std::span<const std::uint8_t> in);

}
