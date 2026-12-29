#pragma once

#include <cstdint>
#include <span>

namespace dwg::core {

[[nodiscard]] std::uint32_t ComputeCrc32(std::span<const std::uint8_t> data,
                                         std::uint32_t seed = 0) noexcept;

[[nodiscard]] std::uint8_t ComputeChecksum8(std::span<const std::uint8_t> data) noexcept;

[[nodiscard]] std::uint16_t ComputeCrc16Dwg(std::span<const std::uint8_t> data,
                                            std::uint16_t seed = 0xC0C1) noexcept;

}
