#pragma once

#include <vector>

#include "dwg/core/model/geometry.hpp"

namespace dwg::rendering {

class ShxFont;

struct ShxShapeShapes {

    [[nodiscard]] static std::vector<std::vector<dwg::core::Vec2>> Strokes(
        const ShxFont& font, int shape_id, double size, double rotation,
        double width_factor, double oblique);
};

}
