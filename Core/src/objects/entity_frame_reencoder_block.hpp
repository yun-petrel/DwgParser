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
#include <string>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/entity_frame_reencoder.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

struct BlockMarkerFrame {
    std::string name;

    bool trailing_nul = false;
};

[[nodiscard]] bool IsBlockMarkerType(std::int16_t type_code) noexcept;

[[nodiscard]] bool TryParseBlockMarkerFrame(io::BitReader& br, io::BitReader* strings,
                                            DwgVersion source, bool is_begin,
                                            BlockMarkerFrame* out);

void WriteBlockMarkerFrame(io::BitWriter& bw, DwgVersion target, bool is_begin,
                           const BlockMarkerFrame& frame, bool* wrote_string_region);

[[nodiscard]] bool TryEmitBlockMarkerFrame(io::BitReader& gr, io::BitReader* strings,
                                           DwgVersion source, DwgVersion target,
                                           std::int16_t type_code, std::uint64_t own_handle,
                                           const GeometryEditMap* edits, Diagnostics& diags,
                                           io::BitWriter& bw, bool* edited,
                                           bool* wrote_string_region);

}
