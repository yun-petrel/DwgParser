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
#include <vector>

#include "dwg/api/database.hpp"
#include "dwg/rendering/draw_device.hpp"

namespace dwg::api::detail {

void DrawArrow(dwg::rendering::DrawDevice& dev, std::uint32_t rgba, double tip_x,
               double tip_y, double nx_x, double nx_y, double size);

bool ProjectMLeader(const EntityInfo& e, dwg::rendering::DrawDevice& dev,
                    const dwg::rendering::StrokeStyle& stroke, std::uint32_t rgba);

}
