#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

class ObjectStreamWriter {
public:
    struct Stats {
        int frames = 0;
        int rejected_starts = 0;
        int crc_mismatch = 0;
    };

    static std::optional<std::vector<std::uint8_t>> Rebuild(
        std::span<const std::uint8_t> data,
        std::vector<std::uint32_t> frame_starts,
        DwgVersion version, Diagnostics& diags, Stats* stats = nullptr);
};

}
