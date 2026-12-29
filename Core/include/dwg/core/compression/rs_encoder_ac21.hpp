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

inline constexpr int kRsN = 255;
inline constexpr int kRsDataBlockSize = 251;
inline constexpr int kRsDataPrimPoly = 0x11D;
inline constexpr int kRsDataCheckBytes = kRsN - kRsDataBlockSize;
inline constexpr int kRsSystemBlockSize = 239;
inline constexpr int kRsSystemPrimPoly = 0x169;

[[nodiscard]] std::vector<std::uint8_t> EncodeRsAc21(std::span<const std::uint8_t> data,
                                                     int factor, int block_size,
                                                     int prim_poly);

void EncodeRsAc21Block(std::span<const std::uint8_t> data, int prim_poly,
                       std::span<std::uint8_t> codeword);

}
