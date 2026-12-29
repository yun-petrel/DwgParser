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
#include <functional>
#include <span>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/objects/object_frame.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

struct WalkStats {
    int objects_seen = 0;
    int frames = 0;
    int errors = 0;
};

struct WalkResult {
    std::vector<ObjectFrame> frames;
    WalkStats stats;
};

[[nodiscard]] WalkResult WalkObjects(std::span<const std::uint8_t> data,
                                     const std::vector<std::pair<std::uint64_t, std::uint32_t>>& map,
                                     DwgVersion version, Diagnostics& diags);

}
