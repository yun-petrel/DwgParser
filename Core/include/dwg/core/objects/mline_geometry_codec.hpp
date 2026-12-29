#pragma once

#include <cstdint>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/model/geometry.hpp"

namespace dwg::core::objects {

struct MlineLineParams {
    std::vector<double> segment_params;
    std::vector<double> area_fill_params;
};

struct MlineVertexData {
    Vec3 position{};
    Vec3 direction{};
    Vec3 miter{};
    std::vector<MlineLineParams> lines;
};

struct MlineGeometry {
    double scale = 1.0;
    std::uint8_t justification = 1;
    Vec3 base_point{};
    Vec3 extrusion{0.0, 0.0, 1.0};
    std::int16_t flags = 0;
    std::uint8_t num_lines = 0;
    std::vector<MlineVertexData> vertices;
};

[[nodiscard]] bool TryParseMlineFrame(io::BitReader& br, MlineGeometry* out);

void WriteMlineFrame(io::BitWriter& w, const MlineGeometry& g);

}
