#pragma once

#include <cstddef>
#include <vector>

#include "dwg/core/model/geometry.hpp"

namespace dwg::core {

[[nodiscard]] bool NurbsCanEvaluate(int degree, std::size_t ctrl_count, std::size_t knot_count);

[[nodiscard]] std::vector<Vec2> NurbsSample(const std::vector<Vec2>& ctrl,
                                            const std::vector<double>& knots, int degree,
                                            const std::vector<double>& weights, bool rational,
                                            int steps_per_span = 24);

}
