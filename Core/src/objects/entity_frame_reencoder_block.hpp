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
