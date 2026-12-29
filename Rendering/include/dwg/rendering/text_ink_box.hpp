#pragma once

#include "dwg/core/model/geometry.hpp"
#include "dwg/rendering/draw_device.hpp"

namespace dwg::rendering {

[[nodiscard]] dwg::core::Box3 TextInkBoxWorld(const TextRequest& text);

}
