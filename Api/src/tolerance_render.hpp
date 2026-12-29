#pragma once

#include <cstdint>

#include "dwg/api/database.hpp"
#include "dwg/rendering/draw_device.hpp"

namespace dwg::api {

bool RenderToleranceFcf(const EntityInfo& e, dwg::rendering::DrawDevice& dev,
                        const dwg::rendering::StrokeStyle& stroke);

}
