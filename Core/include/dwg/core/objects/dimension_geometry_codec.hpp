#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/model/geometry.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core {
class Diagnostics;
}

namespace dwg::core::objects {

struct DimensionGeometry {

    std::uint8_t class_version = 0;
    Vec3 extrusion{0.0, 0.0, 1.0};
    double text_midpt_x = 0.0;
    double text_midpt_y = 0.0;
    double elevation = 0.0;
    std::uint8_t text_flags = 0;
    std::string user_text;
    bool user_text_trailing_nul = false;
    bool has_string_region = true;
    double text_rotation = 0.0;
    double horiz_dir = 0.0;
    Vec3 ins_scale{1.0, 1.0, 1.0};
    double ins_rotation = 0.0;
    std::int16_t attachment = 0;
    std::int16_t lspace_style = 0;
    double lspace_factor = 0.0;
    double act_measurement = 0.0;
    bool unknown_bit = false;
    bool flip_arrow1 = false;
    bool flip_arrow2 = false;
    double clone_ins_pt_x = 0.0;
    double clone_ins_pt_y = 0.0;

    std::vector<Vec3> points;
    double oblique = 0.0;
    double dim_rotation = 0.0;
    double leader_length = 0.0;
    std::uint8_t ordinate_flag = 0;
};

[[nodiscard]] bool TryParseDimensionFrame(io::BitReader& br, io::BitReader* strings,
                                          DwgVersion version, std::int16_t type_code,
                                          DimensionGeometry* out);

void WriteDimensionFrame(io::BitWriter& w, DwgVersion version, std::int16_t type_code,
                         const DimensionGeometry& g, Diagnostics* diags = nullptr);

}
