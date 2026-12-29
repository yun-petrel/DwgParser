#pragma once

#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include "dwg/core/diagnostics.hpp"

namespace dwg::core::objects {

struct HandleOffset {
    std::uint64_t handle = 0;
    std::uint32_t offset = 0;
};

[[nodiscard]] std::vector<HandleOffset> ParseHandleOffsets(std::span<const std::uint8_t> handles,
                                                           Diagnostics& diags);

}
