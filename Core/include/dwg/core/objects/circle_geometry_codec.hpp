#pragma once

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/model/geometry.hpp"

namespace dwg::core::objects {

struct CircleGeometry {
    Vec3 center{0.0, 0.0, 0.0};
    double radius = 0.0;
    double thickness = 0.0;
    Vec3 extrusion{0.0, 0.0, 1.0};
};

struct ArcGeometry {
    Vec3 center{0.0, 0.0, 0.0};
    double radius = 0.0;
    double start_angle = 0.0;
    double end_angle = 0.0;
    double thickness = 0.0;
    Vec3 extrusion{0.0, 0.0, 1.0};
};

[[nodiscard]] bool TryParseCircleGeometry(io::BitReader& br, CircleGeometry* out);

void WriteCircleGeometry(io::BitWriter& w, const CircleGeometry& g);

[[nodiscard]] bool TryParseArcGeometry(io::BitReader& br, ArcGeometry* out);

void WriteArcGeometry(io::BitWriter& w, const ArcGeometry& g);

}
