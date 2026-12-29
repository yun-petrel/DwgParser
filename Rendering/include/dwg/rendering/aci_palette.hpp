#pragma once

#include <cstdint>

namespace dwg::rendering {

inline constexpr std::uint16_t kAciByBlock = 0;

inline constexpr std::uint16_t kAciByLayer = 256;

[[nodiscard]] std::uint32_t AciRgb(std::uint16_t aci) noexcept;

[[nodiscard]] std::uint32_t AdaptInkForLightBackground(std::uint32_t rgb) noexcept;

[[nodiscard]] std::uint32_t AdaptInkForDarkBackground(std::uint32_t rgb) noexcept;

[[nodiscard]] std::uint32_t AdaptInkForBackground(std::uint32_t rgb, bool dark) noexcept;

}
