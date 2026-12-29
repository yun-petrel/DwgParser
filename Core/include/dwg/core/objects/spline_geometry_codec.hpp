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
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/model/geometry.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

struct SplineGeometry {
    std::int32_t scenario = 0;
    std::int32_t flags1 = 0;
    std::int32_t knot_param = 0;
    std::int32_t degree = 0;
    bool nurbs_branch = false;

    bool rational = false;
    bool closed = false;
    bool periodic = false;
    double knot_tolerance = 0.0;
    double control_tolerance = 0.0;
    std::vector<double> knots;
    std::vector<Vec3> control_points;
    std::vector<double> weights;

    double fit_tolerance = 0.0;
    Vec3 begin_tangent{0.0, 0.0, 0.0};
    Vec3 end_tangent{0.0, 0.0, 0.0};
    std::vector<Vec3> fit_points;
};

[[nodiscard]] bool TryParseSplineGeometry(io::BitReader& br, DwgVersion version,
                                          SplineGeometry* out);

void WriteSplineGeometry(io::BitWriter& w, DwgVersion version, const SplineGeometry& g);

void NormalizeSplineHeaderForUplift(DwgVersion src, DwgVersion dst, SplineGeometry* g);

}
