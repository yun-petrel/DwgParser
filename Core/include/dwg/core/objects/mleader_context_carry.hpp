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

namespace dwg::core {

struct MLeaderObjectContextDataCapture;

struct MLeaderContextCarryResult {
    bool carried = false;
    std::string why;
    std::vector<std::uint8_t> frame;
};

[[nodiscard]] MLeaderContextCarryResult CarryMLeaderObjectContextFrame(
    std::span<const std::uint8_t> object_stream, std::size_t frame_start_byte,
    const MLeaderObjectContextDataCapture& capture, DwgVersion version);

}
