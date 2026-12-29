#pragma once

#include <array>
#include <cstdint>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/model/geometry.hpp"

namespace dwg::core::objects {

struct Face3dGeometry {
    bool invis_flags_absent = false;
    bool corner_z_is_zero = false;
    std::array<Vec3, 4> corners{};
    std::int16_t invis_flags = 0;
};

[[nodiscard]] bool TryParseFace3dGeometry(io::BitReader& br, Face3dGeometry* out);

void WriteFace3dGeometry(io::BitWriter& w, const Face3dGeometry& g);

}
