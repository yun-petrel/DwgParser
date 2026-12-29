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

#include "dwg/core/model/geometry.hpp"

namespace dwg::core::format {

struct SatTextGeometry {

    struct Transform {
        bool valid = false;
        double m[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        double t[3] = {0, 0, 0};
        [[nodiscard]] Vec3 Apply(const Vec3& p) const noexcept {
            return Vec3{m[0] * p.x + m[1] * p.y + m[2] * p.z + t[0],
                        m[3] * p.x + m[4] * p.y + m[5] * p.z + t[1],
                        m[6] * p.x + m[7] * p.y + m[8] * p.z + t[2]};
        }
    };

    static bool TryReadVertices(std::span<const std::uint8_t> sat, std::vector<Vec3>& vertices);

    static bool TryReadVertices(const std::string& sat_text, std::vector<Vec3>& vertices);

    static bool TryReadTransform(const std::string& sat_text, Transform& out);

    static bool TryReadVerticesTransformed(const std::string& sat_text,
                                           std::vector<Vec3>& vertices);
};

}
