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

inline constexpr int kRsMaxEncodableDistance = 49151;

[[nodiscard]] std::vector<std::uint8_t> CompressRs(std::span<const std::uint8_t> data);

[[nodiscard]] std::vector<std::uint8_t> CompressRsStream(std::span<const std::uint8_t> data);

[[nodiscard]] std::vector<std::uint8_t> StoreRs(std::span<const std::uint8_t> data);

inline constexpr int kRsTailPadBytes = 2;

[[nodiscard]] std::size_t StoredRsSize(std::size_t decompressed_size) noexcept;

}
