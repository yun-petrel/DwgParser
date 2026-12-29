#pragma once

#include <array>
#include <cstdint>
#include <span>

namespace dwg::core::compression {

class CrcRandomEncoder {
public:
    static constexpr int kTableSize = 0x270;
    static constexpr int kPaddingSize = 0x80;

    explicit CrcRandomEncoder(std::uint64_t seed) noexcept;

    [[nodiscard]] std::uint64_t NextU64() noexcept;

    [[nodiscard]] std::uint64_t Encode(std::uint32_t value) noexcept;

    [[nodiscard]] std::uint64_t EncodeCrcSeed(std::uint64_t seed) noexcept {
        return Encode(static_cast<std::uint32_t>(seed));
    }

    void FillRandom(std::span<std::uint8_t> buffer) noexcept;

private:
    void UpdateIndex() noexcept;

    std::array<std::uint32_t, kTableSize> table_{};
    std::array<std::uint32_t, kPaddingSize> padding_{};
    int index_ = 0;
};

}
