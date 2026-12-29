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
#include <span>

#include <map>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/entity_common_section.hpp"
#include "dwg/core/objects/entity_frame_reencoder.hpp"
#include "dwg/core/objects/modeler_geometry_codec.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

struct GeometryFrameInput {
    std::span<const std::uint8_t> data;
    DwgVersion version = DwgVersion::kUnknown;
    DwgVersion dst_version = DwgVersion::kUnknown;
    std::int16_t type_code = 0;
    std::int64_t hs = 0;
    std::int64_t string_stream_start = -1;
    std::uint64_t own_handle = 0;
    const EntityCommonSection* sec = nullptr;
    const GeometryEditMap* edits = nullptr;
    const AcisPayloadMap* acis_payloads = nullptr;
    io::BitReader* gr = nullptr;
    io::BitReader* strings = nullptr;
    io::BitWriter* bw = nullptr;
    io::BitWriter* w = nullptr;
    Diagnostics* diags = nullptr;
};

struct GeometryFrameOutcome {
    bool geometry_reencoded = false;
    bool wrote_string_region = false;
    bool edited = false;

    bool src_geom_ends_at_hs = false;

    bool table_down = false;
    std::int32_t table_cols = 0;
    std::int32_t table_rows = 0;

    bool table_up = false;
    std::vector<bool> table_cell_has_content;

    std::int32_t viewport_frozen_layers = 0;

    std::int32_t mleader_line_count = 0;
};

bool ReencodeEntityGeometryFrame(const GeometryFrameInput& in, GeometryFrameOutcome* out);

}
