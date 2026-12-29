#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace dwg::core::compression {

inline constexpr int kRsN = 255;
inline constexpr int kRsDataBlockSize = 251;
inline constexpr int kRsDataPrimPoly = 0x11D;
inline constexpr int kRsDataCheckBytes = kRsN - kRsDataBlockSize;
inline constexpr int kRsSystemBlockSize = 239;
inline constexpr int kRsSystemPrimPoly = 0x169;

[[nodiscard]] std::vector<std::uint8_t> EncodeRsAc21(std::span<const std::uint8_t> data,
                                                     int factor, int block_size,
                                                     int prim_poly);

void EncodeRsAc21Block(std::span<const std::uint8_t> data, int prim_poly,
                       std::span<std::uint8_t> codeword);

}
