#pragma once

#include <cstdint>
#include <span>
#include <string>

namespace dwg::core::compat {

[[nodiscard]] std::uint32_t GbkToUnicode(std::uint8_t lead, std::uint8_t trail) noexcept;

[[nodiscard]] bool TryDecodeGbk(std::span<const std::uint8_t> bytes, std::string& utf8_out);

[[nodiscard]] std::uint16_t UnicodeToGbk(std::uint32_t codepoint) noexcept;

}
