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

namespace dwg::core::compression {

struct RsBlockShape {

    std::uint32_t data_bytes = 239;

    std::uint32_t parity_total = 255;
};

inline constexpr RsBlockShape kRsSystem{239, 255};

inline constexpr RsBlockShape kRsData{251, 255};

[[nodiscard]] std::vector<std::uint8_t> DeinterleaveRs(std::span<const std::uint8_t> file,
                                                       std::size_t start, std::uint32_t blocks,
                                                       RsBlockShape shape);

[[nodiscard]] std::size_t RsDataLength(std::size_t disk_length, RsBlockShape shape) noexcept;

}
