// DwgParser - Copyright (C) 2026 yun-petrel
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as published
// by the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.
//
// SPDX-License-Identifier: AGPL-3.0-or-later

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
