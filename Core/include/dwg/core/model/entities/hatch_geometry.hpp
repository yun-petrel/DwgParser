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
#include <utility>
#include <vector>

#include "dwg/core/model/entities/hatch.hpp"

namespace dwg::core {

inline constexpr double kHatchSolidFillOpacity = 1.0;

inline constexpr std::uint8_t kHatchSolidFillAlpha = 255;

[[nodiscard]] std::vector<std::vector<Vec2>> HatchBoundaryRings(const Hatch& hatch);

[[nodiscard]] std::vector<std::pair<Vec2, Vec2>> HatchPatternSegments(const Hatch& hatch);

void SampleBulge(std::vector<Vec2>& pts, Vec2 p1, Vec2 p2, double bulge);

[[nodiscard]] std::vector<std::vector<std::size_t>> HatchFillGroups(
    const std::vector<std::vector<Vec2>>& rings, std::int16_t style);

}
