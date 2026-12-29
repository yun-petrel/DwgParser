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

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

struct Polyline3dGeometry {
    std::uint8_t flag = 0;
    std::uint8_t curve_type = 0;
    std::int32_t num_owned = 0;
};

[[nodiscard]] inline bool TryParsePolyline3dGeometry(io::BitReader& br, DwgVersion version,
                                                     Polyline3dGeometry* out) {
    if (out == nullptr) return false;
    Polyline3dGeometry g;
    g.curve_type = br.ReadRC();
    g.flag = br.ReadRC();
    if (version != DwgVersion::kAc1015) {
        const std::uint32_t num_owned = br.ReadBL();
        if (num_owned > 100000U) return false;
        g.num_owned = static_cast<std::int32_t>(num_owned);
    }
    *out = g;
    return true;
}

inline void WritePolyline3dGeometry(io::BitWriter& bw, DwgVersion dst_version,
                                    const Polyline3dGeometry& g) {
    bw.WriteRC(g.curve_type);
    bw.WriteRC(g.flag);
    if (dst_version != DwgVersion::kAc1015) {
        bw.WriteBL(static_cast<std::uint32_t>(g.num_owned));
    }
}

inline void SetPolyline3dClosed(Polyline3dGeometry* geometry, bool closed) noexcept {
    if (geometry == nullptr) return;
    if (closed) {
        geometry->flag = static_cast<std::uint8_t>(geometry->flag | 0x01U);
    } else {
        geometry->flag = static_cast<std::uint8_t>(geometry->flag & ~0x01U);
    }
}

}
