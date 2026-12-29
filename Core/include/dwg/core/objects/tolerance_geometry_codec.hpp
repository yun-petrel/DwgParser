#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/model/geometry.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core {
class Diagnostics;
}

namespace dwg::core::objects {

struct ToleranceGeometry {
    Vec3 insertion{0.0, 0.0, 0.0};
    Vec3 direction{0.0, 0.0, 0.0};
    Vec3 normal{0.0, 0.0, 1.0};

    std::int16_t content_len = 0;
    std::vector<std::uint8_t> content_bytes;

    std::int64_t tail_bit_len = 0;
    std::vector<std::uint8_t> tail_bytes;
};

[[nodiscard]] bool TryParseToleranceGeometry(io::BitReader& br, DwgVersion version,
                                             std::int64_t window_end_bit,
                                             ToleranceGeometry* out);

void WriteToleranceGeometry(io::BitWriter& w, DwgVersion version,
                            const ToleranceGeometry& g);

[[nodiscard]] bool WriteToleranceGeometryCrossVersion(io::BitWriter& w,
                                                      DwgVersion dst_version,
                                                      const ToleranceGeometry& g,
                                                      std::string_view text,
                                                      Diagnostics* diags);

}
