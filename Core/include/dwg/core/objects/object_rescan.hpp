#pragma once

#include <cstdint>
#include <set>
#include <span>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/objects/object_walker.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

struct RescanResult {
    std::vector<ObjectFrame> frames;
    int objects_seen = 0;
};

[[nodiscard]] RescanResult RescanUnmappedObjects(std::span<const std::uint8_t> data,
                                                 DwgVersion version,
                                                 const std::set<std::uint32_t>& seen_offsets,
                                                 Diagnostics& diags);

}
