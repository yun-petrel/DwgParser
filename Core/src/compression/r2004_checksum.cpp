#include "dwg/core/compression/r2004_checksum.hpp"

#include <algorithm>

namespace dwg::core::compression {

std::uint32_t ComputeR2004Checksum(std::uint32_t seed,
                                   std::span<const std::uint8_t> data,
                                   bool skip_checksum) noexcept {
    constexpr std::size_t kChunkMax = 0x15B0;
    constexpr std::uint32_t kMod = 0xFFF1;
    std::uint32_t sum1 = seed & 0xFFFF;
    std::uint32_t sum2 = seed >> 16;
    std::size_t pos = 0;
    while (pos < data.size()) {
        const std::size_t chunk = std::min(data.size() - pos, kChunkMax);
        for (std::size_t i = 0; i < chunk; ++i, ++pos) {
            if (!skip_checksum || pos < 16 || pos >= 20) sum1 += data[pos];
            sum2 += sum1;
        }
        sum1 %= kMod;
        sum2 %= kMod;
    }
    return (sum2 << 16) | sum1;
}

}
