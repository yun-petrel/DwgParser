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
