#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/version.hpp"

namespace dwg::core {

struct MLeaderObjectContextDataCapture;

struct MLeaderContextCarryResult {
    bool carried = false;
    std::string why;
    std::vector<std::uint8_t> frame;
};

[[nodiscard]] MLeaderContextCarryResult CarryMLeaderObjectContextFrame(
    std::span<const std::uint8_t> object_stream, std::size_t frame_start_byte,
    const MLeaderObjectContextDataCapture& capture, DwgVersion version);

}
