#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace dwg::core::compression {

inline constexpr int kRsMaxEncodableDistance = 49151;

[[nodiscard]] std::vector<std::uint8_t> CompressRs(std::span<const std::uint8_t> data);

[[nodiscard]] std::vector<std::uint8_t> CompressRsStream(std::span<const std::uint8_t> data);

[[nodiscard]] std::vector<std::uint8_t> StoreRs(std::span<const std::uint8_t> data);

inline constexpr int kRsTailPadBytes = 2;

[[nodiscard]] std::size_t StoredRsSize(std::size_t decompressed_size) noexcept;

}
