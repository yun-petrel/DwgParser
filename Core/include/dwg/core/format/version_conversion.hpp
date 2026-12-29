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
#include <map>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core {

struct ConvertStats {

    int frames_total = 0;
    int frames_reencoded = 0;
    int frames_carried = 0;
    int frames_rejected = 0;
    int cross_family_carried = 0;
    std::map<std::int16_t, int> cross_family_by_type;
    int prune = 0;
    int prune_appid = 0;
    int prune_xrecord = 0;
    int prune_dict = 0;

    int sections_reencoded = 0;
    int sections_carried = 0;
    int sections_dropped = 0;
    std::vector<std::string> notes;
};

[[nodiscard]] bool TryConvertVersion(std::span<const std::uint8_t> source, DwgVersion target,
                                     std::vector<std::uint8_t>* out, Diagnostics& diags,
                                     ConvertStats* stats = nullptr);

}
