#include "dwg/rendering/draw_device.hpp"

namespace dwg::rendering {

void DrawDevice::FillPolygonWithHoles(std::span<const std::vector<dwg::core::Vec2>> rings,
                                      const FillStyle& fill) {

    for (const auto& ring : rings) {
        if (ring.size() < 3) continue;
        FillPolygon(ring, fill);
    }
}

}
