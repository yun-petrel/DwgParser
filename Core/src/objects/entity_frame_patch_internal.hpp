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
#include <string>
#include <vector>

#include "dwg/core/version.hpp"

namespace dwg::core::objects {

bool TryReadMs(std::span<const std::uint8_t> data, std::size_t offset,
               std::size_t& consumed, std::uint32_t& value);

bool PatchFrameLengthFields(std::vector<std::uint8_t>& bytes, std::size_t ms_consumed,
                            std::size_t umc_len, DwgVersion version,
                            std::uint32_t old_bitsize, std::size_t type_code_bits,
                            std::int64_t bitsize_delta, std::int64_t umc_delta,
                            std::uint64_t old_umc, std::string* why);

}
