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

#include "dwg/core/format/class_table.hpp"

namespace dwg::core::format {

[[nodiscard]] bool IsBridgeableFrameClass(const ClassTable& classes, std::int16_t type_code);

enum class BridgeTargetLane {
    kR2007 = 0,
    kR2004 = 1,
    kR2000 = 2,
};

[[nodiscard]] std::optional<std::vector<std::uint8_t>> BridgeFrameHeadFamily(
    std::span<const std::uint8_t> frame, std::string* why,
    BridgeTargetLane lane = BridgeTargetLane::kR2007);

}
