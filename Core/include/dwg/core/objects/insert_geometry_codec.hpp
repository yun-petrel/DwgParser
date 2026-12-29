#pragma once

#include <cstdint>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/model/geometry.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

struct InsertGeometry {
    Vec3 position{0.0, 0.0, 0.0};
    std::uint8_t scale_flag = 3;
    double scale_x = 1.0;
    double scale_y = 1.0;
    double scale_z = 1.0;
    double rotation = 0.0;
    Vec3 extrusion{0.0, 0.0, 1.0};
    bool has_attribs = false;
    std::int32_t num_owned = 0;
    bool is_minsert = false;
    std::int16_t num_columns = 0;
    std::int16_t num_rows = 0;
    double column_spacing = 0.0;
    double row_spacing = 0.0;
};

[[nodiscard]] bool TryParseInsertGeometry(io::BitReader& br, DwgVersion version,
                                          bool is_minsert, InsertGeometry* out);

void WriteInsertGeometry(io::BitWriter& w, DwgVersion version,
                         const InsertGeometry& g);

}
