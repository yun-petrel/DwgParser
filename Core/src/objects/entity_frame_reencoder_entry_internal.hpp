#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <vector>

#include "dwg/core/objects/entity_frame_reencoder.hpp"

namespace dwg::core::objects::detail {

[[nodiscard]] std::optional<ReencodedFrame> ReencodeEntityFrameImpl(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    DwgVersion dst_version, Diagnostics& diags, const GeometryEditMap* edits,
    const format::ClassTable* classes, bool allow_resize, const format::TargetShape* dst,
    std::uint16_t legacy_codepage,
    const std::map<std::uint64_t, std::vector<std::uint8_t>>* acis_payloads,
    const EntityChainStampMap* chain_stamps, const ViewportVxStampMap* vx_stamps);

}
