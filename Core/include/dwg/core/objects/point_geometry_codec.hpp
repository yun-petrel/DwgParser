#pragma once

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/model/geometry.hpp"

namespace dwg::core::objects {

struct PointGeometry {
    Vec3 position{0.0, 0.0, 0.0};
    double thickness = 0.0;
    Vec3 extrusion{0.0, 0.0, 1.0};
    double x_angle = 0.0;
};

[[nodiscard]] bool TryParsePointGeometry(io::BitReader& br, PointGeometry* out);

void WritePointGeometry(io::BitWriter& w, const PointGeometry& g);

}
