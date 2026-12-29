#pragma once

#include <cstdint>
#include <functional>
#include <span>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/objects/object_frame.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

struct WalkStats {
    int objects_seen = 0;
    int frames = 0;
    int errors = 0;
};

struct WalkResult {
    std::vector<ObjectFrame> frames;
    WalkStats stats;
};

[[nodiscard]] WalkResult WalkObjects(std::span<const std::uint8_t> data,
                                     const std::vector<std::pair<std::uint64_t, std::uint32_t>>& map,
                                     DwgVersion version, Diagnostics& diags);

}
