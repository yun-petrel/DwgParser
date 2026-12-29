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
