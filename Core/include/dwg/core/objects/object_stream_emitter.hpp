#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

struct ObjectStreamFrame {
    std::uint64_t handle = 0;
    std::vector<std::uint8_t> bytes;
};

struct EmittedObjectStream {
    std::vector<std::uint8_t> bytes;
    std::vector<std::pair<std::uint64_t, std::uint32_t>> handle_offsets;
};

class ObjectStreamEmitter {
public:

    [[nodiscard]] static std::optional<EmittedObjectStream> Emit(
        std::span<const ObjectStreamFrame> frames, DwgVersion version, Diagnostics& diags);
};

}
