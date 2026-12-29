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

#include "dwg/api/database.hpp"
#include "dwg/core/model/geometry.hpp"
#include "dwg/rendering/text_backend.hpp"

namespace dwg::api {

std::uint32_t InkOf(const EntityInfo& e, bool dark = false) noexcept;

std::pair<double, double> TableSize(const EntityInfo& e) noexcept;

struct TableBasis {
    dwg::core::Vec2 origin{};
    dwg::core::Vec2 right{1.0, 0.0};
    dwg::core::Vec2 down{0.0, -1.0};
    double angle = 0.0;
    bool rotated = false;

    [[nodiscard]] dwg::core::Vec2 Apply(double u, double v) const noexcept {
        return {origin.x + u * right.x + v * down.x,
                origin.y + u * right.y + v * down.y};
    }
};

[[nodiscard]] TableBasis TableBasisOf(const EntityInfo& e) noexcept;

[[nodiscard]] const Point& TextAnchorOf(const EntityInfo& e) noexcept;

dwg::rendering::TextRequest MakeTextRequest(const EntityInfo& e);

struct TableMergedSpan {
    std::size_t top = 0;
    std::size_t left = 0;
    std::size_t bottom = 0;
    std::size_t right = 0;
};

struct TableCellText {
    double left = 0.0;
    double top = 0.0;
    double right = 0.0;
    double bottom = 0.0;
    dwg::rendering::TextRequest req{};
};

[[nodiscard]] std::vector<TableMergedSpan> TableMergedSpans(const EntityInfo& entity);

[[nodiscard]] std::vector<TableCellText> TableCellTexts(const EntityInfo& entity);

struct FramePoints {
    std::vector<double> xs;
    std::vector<double> ys;
    void Add(const dwg::core::Vec3& p) {
        xs.push_back(p.x);
        ys.push_back(p.y);
    }
};

double Percentile(const std::vector<double>& sorted, double p);

dwg::core::Box3 RobustFrameBox(const FramePoints& pts, const dwg::core::Box3& full);

}
