#include "dwg/core/compression/crc.hpp"

#include <array>

namespace dwg::core {
namespace {

std::array<std::uint32_t, 256> BuildCrc32Table() noexcept {
    std::array<std::uint32_t, 256> table{};
    constexpr std::uint32_t kPolynomial = 0xEDB88320u;
    for (std::uint32_t i = 0; i < 256; ++i) {
        std::uint32_t crc = i;
        for (int j = 0; j < 8; ++j)
            crc = (crc & 1) != 0 ? (crc >> 1) ^ kPolynomial : crc >> 1;
        table[i] = crc;
    }
    return table;
}

std::array<std::uint16_t, 256> BuildCrc16DwgTable() noexcept {
    std::array<std::uint16_t, 256> table{};
    constexpr std::uint16_t kPolynomial = 0xA001;
    for (std::uint16_t i = 0; i < 256; ++i) {
        std::uint16_t crc = i;
        for (int j = 0; j < 8; ++j)
            crc = (crc & 1) != 0 ? static_cast<std::uint16_t>((crc >> 1) ^ kPolynomial)
                                 : static_cast<std::uint16_t>(crc >> 1);
        table[i] = crc;
    }
    return table;
}

const std::array<std::uint32_t, 256> kCrc32Table = BuildCrc32Table();
const std::array<std::uint16_t, 256> kCrc16DwgTable = BuildCrc16DwgTable();

}

std::uint32_t ComputeCrc32(std::span<const std::uint8_t> data, std::uint32_t seed) noexcept {
    std::uint32_t crc = seed ^ 0xFFFFFFFFu;
    for (const auto b : data) crc = kCrc32Table[(crc ^ b) & 0xFF] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

std::uint8_t ComputeChecksum8(std::span<const std::uint8_t> data) noexcept {
    std::uint8_t sum = 0;
    for (const auto b : data) sum = static_cast<std::uint8_t>(sum + b);
    return sum;
}

std::uint16_t ComputeCrc16Dwg(std::span<const std::uint8_t> data, std::uint16_t seed) noexcept {
    std::uint16_t crc = seed;
    for (const auto b : data)
        crc = static_cast<std::uint16_t>((crc >> 8) ^ kCrc16DwgTable[(crc ^ b) & 0xFF]);
    return crc;
}

}
