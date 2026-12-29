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
