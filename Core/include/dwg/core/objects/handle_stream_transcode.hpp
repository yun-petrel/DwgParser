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

#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/entity_common_section.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

[[nodiscard]] std::optional<std::vector<std::uint8_t>> PatchViewportHandleStream(
    std::span<const std::uint8_t> frame, std::uint64_t own, std::uint64_t prev,
    std::uint64_t next, std::string* why);

[[nodiscard]] bool TranscodeEntityHandleStream(std::span<const std::uint8_t> data,
                                               std::int64_t hs_bit, std::int64_t tail_end_bit,
                                               const EntityCommonSection& sec,
                                               DwgVersion src_version, DwgVersion dst_version,
                                               std::int16_t type_code, io::BitWriter& w,
                                               std::string* why,
                                               std::size_t mleader_line_count = 0);

}
