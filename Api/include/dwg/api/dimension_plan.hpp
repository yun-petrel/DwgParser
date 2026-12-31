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

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "dwg/api/database.hpp"

namespace dwg::api {

struct DimensionSegment {
    Point a;
    Point b;

    bool extension = false;
};

struct DimensionArrow {
    Point tip;
    double dir_x = 0.0;
    double dir_y = 0.0;
};

struct DimensionPlan {
    std::vector<DimensionSegment> lines;
    std::vector<DimensionArrow> arrows;
    double arrow_length = 0.0;
    Point text_pos{};
    double text_rotation = 0.0;
};

[[nodiscard]] std::optional<DimensionPlan> PlanLinearDimension(const EntityInfo& e);

[[nodiscard]] std::optional<DimensionPlan> PlanAngularDimension(const EntityInfo& e);

[[nodiscard]] std::optional<DimensionPlan> PlanRadialDimension(const EntityInfo& e);

[[nodiscard]] std::optional<DimensionPlan> PlanDiametricDimension(const EntityInfo& e);

[[nodiscard]] std::optional<DimensionPlan> PlanOrdinateDimension(const EntityInfo& e);

[[nodiscard]] std::optional<DimensionPlan> PlanDimension(const EntityInfo& e);

[[nodiscard]] std::string FormatAngularDimensionValue(double measurement_rad, int dim_adec,
                                                      int dim_dec, int dim_azin,
                                                      int dim_aunit, bool style_tail_decoded);

[[nodiscard]] std::array<Point, 3> DimensionArrowRing(const DimensionArrow& arrow, double len);

inline constexpr double kDimArrowLen = 2.5;
inline constexpr double kDimExtGap = 0.6;
inline constexpr double kDimExtBeyond = 1.25;
inline constexpr double kDimArrowWidthRatio = 1.0 / 3.0;

inline constexpr double kDimTextGapFallback = 0.625;

inline constexpr double kDimTextBoxHalfInEm = 0.75;

[[nodiscard]] double DimensionTextHalfWidth(const std::string& text, double height);

[[nodiscard]] std::string FormatDimensionValue(double value, double dim_rnd, int dim_dec,
                                               int dim_zin, bool style_tail_decoded);

[[nodiscard]] std::string ApplyDimPost(std::string_view main_value, std::string_view dimpost);

struct DimensionDisplayParams {
    std::int16_t subtype = -1;
    double measurement = 0.0;
    std::string user_text;
    double dim_rnd = 0.0;
    int dim_dec = 3;
    int dim_zin = 0;
    int dim_adec = 0;
    int dim_azin = 0;
    int dim_aunit = 0;
    std::string dim_post;
    bool tail_decoded = false;
};

[[nodiscard]] std::string ComposeDimensionDisplayText(const DimensionDisplayParams& p);

[[nodiscard]] std::string DimensionRenderText(const EntityInfo& e);

[[nodiscard]] std::string DimensionTextRendered(const EntityInfo& e);

[[nodiscard]] EntityInfo DimRenderInfo(const Database& db, const EntityInfo& dim);

[[nodiscard]] std::vector<DimensionSegment> NotchAroundTextBox(
    const std::vector<DimensionSegment>& segs, const Point& center, double rotation,
    const std::string& text, double text_height, double gap);

}
