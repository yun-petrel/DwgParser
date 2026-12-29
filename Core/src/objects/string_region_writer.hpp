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

#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

struct StringRegionSpan {
    bool has_strings = false;
    std::uint32_t data_size = 0;
    std::int64_t stream_start = -1;
    std::int64_t footer_start = -1;
    std::int64_t hs = -1;
};

[[nodiscard]] bool TryReadStringRegionSpan(std::span<const std::uint8_t> data, std::int64_t hs,
                                            StringRegionSpan* out, std::string* why);

[[nodiscard]] bool ReadTuStrings(std::span<const std::uint8_t> data, std::int64_t start,
                                 std::int64_t limit, std::size_t count,
                                 std::vector<std::string>* out, std::int64_t* end,
                                 std::string* why);

[[nodiscard]] bool ReadInlineTv(std::span<const std::uint8_t> data, std::int64_t at,
                                std::string* out, std::int64_t* end, std::string* why);

struct StringRegionWrite {
    bool has_strings = false;
    std::uint32_t data_size = 0;
    std::int64_t footer_start = 0;
    std::int64_t hs_local = 0;
};

[[nodiscard]] StringRegionWrite EmitStringRegion(io::BitWriter& body,
                                                 const std::vector<std::string>& strings);

[[nodiscard]] std::vector<std::uint8_t> AssembleFrameChecked(io::BitWriter& body,
                                                              const StringRegionWrite& region,
                                                              DwgVersion target,
                                                              std::string* why);

}
