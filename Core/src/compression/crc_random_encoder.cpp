#include "dwg/core/compression/crc_random_encoder.hpp"

#include <cstring>

namespace dwg::core::compression {

CrcRandomEncoder::CrcRandomEncoder(std::uint64_t seed) noexcept {
    table_[0] = static_cast<std::uint32_t>(seed) * 0x343FDu + 0x269EC3u;
    table_[1] = static_cast<std::uint32_t>(seed >> 32) * 0x343FDu + 0x269EC3u;
    std::uint32_t value = table_[1];
    for (std::uint32_t i = 2; i < kTableSize; ++i) {
        value = ((value >> 30) ^ value) * 0x6C078965u + i;
        table_[i] = value;
    }
    for (int i = 0; i < kPaddingSize; ++i) {
        UpdateIndex();
        padding_[i] = table_[index_];
        ++index_;
    }
}

void CrcRandomEncoder::UpdateIndex() noexcept {
    if (index_ < kTableSize) return;
    for (int i = 0; i < kTableSize; ++i) {
        const std::uint32_t y = (table_[i] & 0x80000000u) |
                                (table_[(i + 1) % kTableSize] & 0x7FFFFFFFu);
        table_[i] = table_[(i + 0x18D) % kTableSize] ^ (y >> 1);
        if ((y & 1) != 0) table_[i] ^= 0x9908B0DFu;
    }
    index_ = 0;
}

std::uint64_t CrcRandomEncoder::NextU64() noexcept {
    index_ += 2;
    UpdateIndex();
    const std::uint64_t lo = table_[index_];
    const std::uint64_t hi = table_[index_ + 1];
    return lo | (hi << 32);
}

std::uint64_t CrcRandomEncoder::Encode(std::uint32_t value) noexcept {
    const std::uint64_t random = NextU64();
    std::uint32_t lo = static_cast<std::uint32_t>(random) & 0xDF7DF7DFu;
    std::uint32_t hi = static_cast<std::uint32_t>(random >> 32) & 0xF7DF7DF7u;

    if ((value & 0x200) != 0) lo |= 0x20u;
    if ((value & 0x100) != 0) lo |= 0x800u;
    if ((value & 0x080) != 0) lo |= 0x20000u;
    if ((value & 0x040) != 0) lo |= 0x800000u;
    if ((value & 0x020) != 0) lo |= 0x20000000u;
    if ((value & 0x010) != 0) hi |= 0x08u;
    if ((value & 0x008) != 0) hi |= 0x200u;
    if ((value & 0x004) != 0) hi |= 0x8000u;
    if ((value & 0x002) != 0) hi |= 0x200000u;
    if ((value & 0x001) != 0) hi |= 0x8000000u;

    return lo | (static_cast<std::uint64_t>(hi) << 32);
}

void CrcRandomEncoder::FillRandom(std::span<std::uint8_t> buffer) noexcept {
    std::size_t buf_idx = 0, pad_idx = 0;
    while (buf_idx + 4 <= buffer.size()) {
        std::uint32_t val;
        if (pad_idx < padding_.size()) {
            val = padding_[pad_idx++];
        } else {
            ++index_;
            UpdateIndex();
            val = table_[index_];
        }
        buffer[buf_idx++] = static_cast<std::uint8_t>(val);
        buffer[buf_idx++] = static_cast<std::uint8_t>(val >> 8);
        buffer[buf_idx++] = static_cast<std::uint8_t>(val >> 16);
        buffer[buf_idx++] = static_cast<std::uint8_t>(val >> 24);
    }
    if (buf_idx < buffer.size()) {
        std::uint32_t val;
        if (pad_idx < padding_.size()) {
            val = padding_[pad_idx];
        } else {
            ++index_;
            UpdateIndex();
            val = table_[index_];
        }
        std::uint8_t bytes[4];
        std::memcpy(bytes, &val, 4);
        for (std::size_t j = 0; buf_idx < buffer.size(); ++j)
            buffer[buf_idx++] = bytes[j];
    }
}

}
