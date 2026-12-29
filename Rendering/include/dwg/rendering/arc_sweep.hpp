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

#include <cmath>

namespace dwg::rendering {

inline constexpr double kArcTwoPi = 6.283185307179586476925286766559;

[[nodiscard]] inline double NormalizeSweepPositive(double sweep) noexcept {
    if (!std::isfinite(sweep)) return std::nan("");

    double s = std::fmod(sweep, kArcTwoPi);
    if (!(s > 0.0)) s += kArcTwoPi;
    return s;
}

[[nodiscard]] inline double NormalizeSweepPositive(double sweep,
                                                   bool zero_means_full_circle) noexcept {
    if (!zero_means_full_circle && sweep == 0.0) return 0.0;
    return NormalizeSweepPositive(sweep);
}

[[nodiscard]] inline double SweepBetween(double start_angle, double end_angle) noexcept {
    double sweep = end_angle - start_angle;
    if (!std::isfinite(sweep)) return std::nan("");
    if (sweep < 0.0) {
        sweep = std::fmod(sweep, kArcTwoPi);
        if (sweep < 0.0) sweep += kArcTwoPi;
    }
    if (sweep <= 0.0) sweep = kArcTwoPi;
    return sweep;
}

}
