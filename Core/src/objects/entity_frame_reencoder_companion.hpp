#pragma once

#include <cstdint>
#include <optional>
#include <span>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/objects/entity_frame_reencoder.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

[[nodiscard]] std::optional<ReencodedFrame> ReencodeCompanionFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, std::size_t ms_consumed,
    std::size_t umc_len, std::uint32_t ms_size, std::uint64_t frame_end,
    DwgVersion version, DwgVersion dst_version, std::int16_t raw_type_code,
    std::int16_t type_code, const GeometryEditMap* edits, Diagnostics& diags);

}
