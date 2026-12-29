#include "dwg/core/compression/crc64_ac21.hpp"

#include <array>

namespace dwg::core::compression {
namespace {

constexpr std::uint64_t kPolyNormal = 0x42F0E1EBA9EA3693ULL;
constexpr std::uint64_t kPolyMirrored = 0x95AC9329AC4BC9B5ULL;

using Table = std::array<std::uint64_t, 256>;

Table BuildTableNormal() noexcept {
    Table t{};
    for (std::uint64_t i = 0; i < 256; ++i) {
        std::uint64_t c = i << 56;
        for (int k = 0; k < 8; ++k)
            c = (c & 0x8000000000000000ULL) != 0 ? (c << 1) ^ kPolyNormal : c << 1;
        t[i] = c;
    }
    return t;
}

Table BuildTableMirrored() noexcept {
    Table t{};
    for (std::uint64_t i = 0; i < 256; ++i) {
        std::uint64_t c = i;
        for (int k = 0; k < 8; ++k)
            c = (c & 1) != 0 ? (c >> 1) ^ kPolyMirrored : c >> 1;
        t[i] = c;
    }
    return t;
}

const Table kTableNormal = BuildTableNormal();
const Table kTableMirrored = BuildTableMirrored();

std::uint64_t Normal(std::uint64_t crc, std::span<const std::uint8_t> data) noexcept {
    for (const auto b : data)
        crc = kTableNormal[(b ^ (crc >> 56)) & 0xFF] ^ (crc << 8);
    return crc;
}

std::uint64_t Mirrored(std::uint64_t crc, std::span<const std::uint8_t> data) noexcept {
    for (const auto b : data)
        crc = (crc >> 8) ^ kTableMirrored[(crc ^ b) & 0xFF];
    return crc;
}

}

std::vector<std::uint8_t> ReorderForCrc(std::span<const std::uint8_t> data) {
    std::vector<std::uint8_t> result(data.size());
    const std::size_t full_blocks = data.size() / 8;
    for (std::size_t b = 0; b < full_blocks; ++b) {
        const std::size_t o = b * 8;
        result[o] = data[o + 6];
        result[o + 1] = data[o + 7];
        result[o + 2] = data[o + 4];
        result[o + 3] = data[o + 5];
        result[o + 4] = data[o + 2];
        result[o + 5] = data[o + 3];
        result[o + 6] = data[o];
        result[o + 7] = data[o + 1];
    }
    const std::size_t base = full_blocks * 8;
    const std::size_t rem = data.size() - base;
    if (rem >= 4) {
        result[base] = data[base + 2];
        result[base + 1] = data[base + 3];
        result[base + 2] = data[base];
        result[base + 3] = data[base + 1];
        for (std::size_t j = 4; j < rem; ++j) result[base + j] = data[base + j];
    } else {
        for (std::size_t j = 0; j < rem; ++j) result[base + j] = data[base + j];
    }
    return result;
}

std::uint64_t UpdateSeed2(std::uint64_t initial_seed, std::uint32_t data_length) noexcept {
    const std::uint64_t len = data_length;
    std::uint64_t seed = (initial_seed + len) * 0x343FDULL + 0x269EC3ULL;
    seed = seed * 0x1000343FDULL + (len + 0x269EC3ULL);
    return ~seed;
}

std::uint64_t UpdateSeed1(std::uint64_t initial_seed, std::uint32_t data_length) noexcept {
    const std::uint64_t len = data_length;
    std::uint64_t seed = (initial_seed + len) * 0x343FDULL + 0x269EC3ULL;
    seed |= seed * (0x343FDULL << 32) + (0x269EC3ULL << 32);
    return ~seed;
}

std::uint64_t NormalCrc64(std::uint64_t seed, std::uint32_t data_length,
                          std::span<const std::uint8_t> data) noexcept {
    return ~Normal(UpdateSeed2(seed, data_length), ReorderForCrc(data));
}

std::uint64_t NormalCrc64Seed1(std::uint64_t seed, std::uint32_t data_length,
                               std::span<const std::uint8_t> data) noexcept {
    return ~Normal(UpdateSeed1(seed, data_length), ReorderForCrc(data));
}

std::uint64_t MirroredCrc64(std::uint64_t seed, std::uint32_t data_length,
                            std::span<const std::uint8_t> data) noexcept {
    return Mirrored(UpdateSeed1(seed, data_length), ReorderForCrc(data));
}

std::uint64_t CheckDataNormalCrc64(std::uint64_t random2,
                                   std::span<const std::uint8_t> data) noexcept {
    return ~Normal(~random2, ReorderForCrc(data));
}

std::uint64_t CheckDataMirroredCrc64(std::uint64_t random1,
                                     std::span<const std::uint8_t> data) noexcept {
    return Mirrored(~random1, ReorderForCrc(data));
}

std::uint64_t HeaderCrc64(std::span<const std::uint8_t> metadata) noexcept {
    std::array<std::uint8_t, 0x110> buf{};
    const std::size_t copy = std::min(metadata.size(), buf.size());
    std::copy(metadata.begin(), metadata.begin() + static_cast<std::ptrdiff_t>(copy),
              buf.begin());
    buf[0x108] = 0;
    buf[0x109] = 0;
    buf[0x10A] = 0;
    buf[0x10B] = 0;
    buf[0x10C] = 0;
    buf[0x10D] = 0;
    buf[0x10E] = 0;
    buf[0x10F] = 0;
    return ~Normal(UpdateSeed2(0, 0x110), ReorderForCrc(buf));
}

std::uint32_t PageChecksum(std::uint32_t seed, std::span<const std::uint8_t> data) noexcept {
    const std::uint64_t seed64 =
        (static_cast<std::uint64_t>(seed) + data.size()) * 0x343FDULL + 0x269EC3ULL;
    std::uint32_t sum1 = static_cast<std::uint32_t>(seed64 & 0xFFFF);
    std::uint32_t sum2 = static_cast<std::uint32_t>((seed64 >> 16) & 0xFFFF);

    constexpr std::size_t kChunkSize = 0x15B0;
    constexpr std::uint32_t kModulus = 0xFFF1;

    std::size_t offset = 0;
    while (offset < data.size()) {
        const std::size_t chunk_end = std::min(offset + kChunkSize, data.size());
        std::size_t i = offset;
        while (i + 8 <= chunk_end) {
            sum1 += data[i + 6]; sum2 += sum1;
            sum1 += data[i + 7]; sum2 += sum1;
            sum1 += data[i + 4]; sum2 += sum1;
            sum1 += data[i + 5]; sum2 += sum1;
            sum1 += data[i + 2]; sum2 += sum1;
            sum1 += data[i + 3]; sum2 += sum1;
            sum1 += data[i];     sum2 += sum1;
            sum1 += data[i + 1]; sum2 += sum1;
            i += 8;
        }

        const std::size_t remaining = chunk_end - i;
        if (remaining >= 4) {
            sum1 += data[i + 2]; sum2 += sum1;
            sum1 += data[i + 3]; sum2 += sum1;
            sum1 += data[i];     sum2 += sum1;
            sum1 += data[i + 1]; sum2 += sum1;
            for (std::size_t j = i + 4; j < chunk_end; ++j) {
                sum1 += data[j];
                sum2 += sum1;
            }
        } else {
            for (std::size_t j = i; j < chunk_end; ++j) {
                sum1 += data[j];
                sum2 += sum1;
            }
        }
        sum1 %= kModulus;
        sum2 %= kModulus;
        offset = chunk_end;
    }
    return (sum2 << 16) | (sum1 & 0xFFFF);
}

}
