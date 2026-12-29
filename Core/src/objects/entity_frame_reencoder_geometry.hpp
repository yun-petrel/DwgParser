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
