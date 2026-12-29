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
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

class ObjectStreamWriter {
public:
    struct Stats {
        int frames = 0;
        int rejected_starts = 0;
        int crc_mismatch = 0;
    };

    static std::optional<std::vector<std::uint8_t>> Rebuild(
        std::span<const std::uint8_t> data,
        std::vector<std::uint32_t> frame_starts,
        DwgVersion version, Diagnostics& diags, Stats* stats = nullptr);
};

}
