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

#include "dwg/rendering/draw_device.hpp"
#include "dwg/rendering/mtext_parser.hpp"

namespace dwg::rendering::detail {

inline double RunWidthFactor(const TextRequest& text, const MTextRun& run) {
    return run.has_width_factor && run.width_factor > 0.0
               ? run.width_factor
               : (text.width_factor > 0.0 ? text.width_factor : 1.0);
}

inline double RunObliqueAngle(const TextRequest& text, const MTextRun& run) {
    return run.has_oblique && std::isfinite(run.oblique_rad)
               ? run.oblique_rad
               : (std::isfinite(text.oblique_angle) ? text.oblique_angle : 0.0);
}

}
