#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace dwg::core::compression {

inline constexpr int kMaxReasonableSize = 256 * 1024 * 1024;

struct DecodeResult {
    std::vector<std::uint8_t> output;

    bool completed = false;
};

struct LiteralMapResult {
    DecodeResult decoded;

    std::vector<std::size_t> literal_offsets;
};

[[nodiscard]] std::optional<std::vector<std::uint8_t>> TryDecompress(
    std::span<const std::uint8_t> source, std::size_t decompressed_size);

[[nodiscard]] std::optional<DecodeResult> TryDecompressSection(
    std::span<const std::uint8_t> source, std::size_t max_output_size);

[[nodiscard]] std::optional<LiteralMapResult> TryDecompressSectionWithLiteralMap(
    std::span<const std::uint8_t> source, std::size_t max_output_size);

[[nodiscard]] std::vector<std::uint8_t> DecodeLenient(std::span<const std::uint8_t> source,
                                                     std::size_t max_output_size) noexcept;

}
