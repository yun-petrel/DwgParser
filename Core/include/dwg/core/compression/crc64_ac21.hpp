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

[[nodiscard]] std::vector<std::uint8_t> ReorderForCrc(std::span<const std::uint8_t> data);

[[nodiscard]] std::uint64_t UpdateSeed2(std::uint64_t initial_seed,
                                        std::uint32_t data_length) noexcept;

[[nodiscard]] std::uint64_t UpdateSeed1(std::uint64_t initial_seed,
                                        std::uint32_t data_length) noexcept;

[[nodiscard]] std::uint64_t NormalCrc64(std::uint64_t seed, std::uint32_t data_length,
                                        std::span<const std::uint8_t> data) noexcept;

[[nodiscard]] std::uint64_t NormalCrc64Seed1(std::uint64_t seed, std::uint32_t data_length,
                                             std::span<const std::uint8_t> data) noexcept;

[[nodiscard]] std::uint64_t MirroredCrc64(std::uint64_t seed, std::uint32_t data_length,
                                          std::span<const std::uint8_t> data) noexcept;

[[nodiscard]] std::uint64_t CheckDataNormalCrc64(std::uint64_t random2,
                                                 std::span<const std::uint8_t> data) noexcept;

[[nodiscard]] std::uint64_t CheckDataMirroredCrc64(std::uint64_t random1,
                                                   std::span<const std::uint8_t> data) noexcept;

[[nodiscard]] std::uint64_t HeaderCrc64(std::span<const std::uint8_t> metadata) noexcept;

[[nodiscard]] std::uint32_t PageChecksum(std::uint32_t seed,
                                         std::span<const std::uint8_t> data) noexcept;

}
