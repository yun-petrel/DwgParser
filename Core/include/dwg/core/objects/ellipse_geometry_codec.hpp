#pragma once

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/model/geometry.hpp"

namespace dwg::core::objects {

struct EllipseGeometry {
    Vec3 center{0.0, 0.0, 0.0};
    Vec3 major_axis{0.0, 0.0, 0.0};
    Vec3 normal{0.0, 0.0, 1.0};
    double axis_ratio = 1.0;
    double start_angle = 0.0;
    double end_angle = 0.0;
};

[[nodiscard]] bool TryParseEllipseGeometry(io::BitReader& br, EllipseGeometry* out);

void WriteEllipseGeometry(io::BitWriter& w, const EllipseGeometry& g);

}
