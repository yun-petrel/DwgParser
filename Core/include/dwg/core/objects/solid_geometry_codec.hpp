#pragma once

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/model/geometry.hpp"

namespace dwg::core::objects {

struct SolidGeometry {
    double thickness = 0.0;
    double elevation = 0.0;
    Vec2 corners[4]{};
    Vec3 extrusion{0.0, 0.0, 1.0};
};

[[nodiscard]] bool TryParseSolidGeometry(io::BitReader& br, SolidGeometry* out);

void WriteSolidGeometry(io::BitWriter& w, const SolidGeometry& g);

}
