#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace dwg::core::compression {

struct RsBlockShape {

    std::uint32_t data_bytes = 239;

    std::uint32_t parity_total = 255;
};

inline constexpr RsBlockShape kRsSystem{239, 255};

inline constexpr RsBlockShape kRsData{251, 255};

[[nodiscard]] std::vector<std::uint8_t> DeinterleaveRs(std::span<const std::uint8_t> file,
                                                       std::size_t start, std::uint32_t blocks,
                                                       RsBlockShape shape);

[[nodiscard]] std::size_t RsDataLength(std::size_t disk_length, RsBlockShape shape) noexcept;

}
