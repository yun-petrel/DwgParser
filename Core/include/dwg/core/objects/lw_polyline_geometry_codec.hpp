#pragma once

#include <cstdint>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/model/geometry.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

struct LwPolylineGeometry {
    std::int16_t flag = 0;
    double constant_width = 0.0;
    double elevation = 0.0;
    double thickness = 0.0;
    Vec3 extrusion{0.0, 0.0, 1.0};
    std::vector<Vec2> points;
    std::vector<double> bulges;
    std::vector<std::int32_t> vertex_ids;
    std::vector<double> start_widths;
    std::vector<double> end_widths;
};

[[nodiscard]] bool TryParseLwPolylineGeometry(io::BitReader& br, DwgVersion version,
                                              LwPolylineGeometry* out);

void WriteLwPolylineGeometry(io::BitWriter& w, DwgVersion version,
                             const LwPolylineGeometry& g);

}
