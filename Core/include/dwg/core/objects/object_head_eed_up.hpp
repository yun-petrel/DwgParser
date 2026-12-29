#pragma once

#include <cstdint>
#include <span>
#include <string>

#include "dwg/core/io/bit_writer.hpp"

namespace dwg::core::objects::eed_up {

[[nodiscard]] bool CanUpgrade(std::span<const std::uint8_t> data, std::int64_t eed_start,
                              std::int64_t eed_end);

[[nodiscard]] bool TryWrite(io::BitWriter& out, std::span<const std::uint8_t> data,
                            std::int64_t eed_start, std::int64_t eed_end, std::string* why);

void ResetFallback() noexcept;
void NoteFallback(const std::string& why);
[[nodiscard]] bool HasFallback() noexcept;
[[nodiscard]] std::string LastFallback() noexcept;

}
