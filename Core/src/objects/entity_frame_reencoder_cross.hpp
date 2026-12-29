#pragma once

#include <cstdint>
#include <span>

#include "dwg/core/format/target_shape.hpp"
#include "dwg/core/objects/entity_common_section.hpp"
#include "dwg/core/objects/entity_frame_reencoder.hpp"

namespace dwg::core::objects {

std::optional<ReencodedFrame> ReencodeCrossVersionFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion src_version,
    const format::TargetShape& dst, const EntityCommonSection& sec, std::int16_t type_code,
    std::int64_t hs, std::uint64_t frame_end, const GeometryEditMap* edits, Diagnostics& diags);

}
