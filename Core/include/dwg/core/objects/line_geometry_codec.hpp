#pragma once

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/model/geometry.hpp"

namespace dwg::core::objects {

struct LineGeometry {
    Vec3 start{0.0, 0.0, 0.0};
    Vec3 end{0.0, 0.0, 0.0};
    double thickness = 0.0;
    Vec3 extrusion{0.0, 0.0, 1.0};
};

[[nodiscard]] bool TryParseLineGeometry(io::BitReader& br, LineGeometry* out);

void WriteLineGeometry(io::BitWriter& w, const LineGeometry& g);

}
