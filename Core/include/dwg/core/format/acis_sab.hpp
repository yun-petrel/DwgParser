#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "dwg/core/model/geometry.hpp"

namespace dwg::core::format {

struct AcisSab {

    static bool TryReadVertices(std::span<const std::uint8_t> sab, std::vector<Vec3>& vertices,
                                bool* wcs = nullptr);
};

}
