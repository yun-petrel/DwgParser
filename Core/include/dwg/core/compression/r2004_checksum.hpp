#pragma once

#include <cstdint>
#include <span>

namespace dwg::core::compression {

[[nodiscard]] std::uint32_t ComputeR2004Checksum(
    std::uint32_t seed, std::span<const std::uint8_t> data,
    bool skip_checksum = false) noexcept;

}
