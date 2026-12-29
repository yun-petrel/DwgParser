#include "dwg/rendering/aci_palette.hpp"

#include "dwg/core/model/aci_palette.hpp"

namespace dwg::rendering {

std::uint32_t AciRgb(std::uint16_t aci) noexcept {
    if (aci >= dwg::core::aci_palette::kCount) return 0;
    const auto& c = dwg::core::aci_palette::kRgb[aci];
    return (static_cast<std::uint32_t>(c[0]) << 16) | (static_cast<std::uint32_t>(c[1]) << 8) |
           static_cast<std::uint32_t>(c[2]);
}

std::uint32_t AdaptInkForLightBackground(std::uint32_t rgb) noexcept {
    return (rgb & 0xFFFFFFu) == 0xFFFFFFu ? 0x000000u : (rgb & 0xFFFFFFu);
}

std::uint32_t AdaptInkForDarkBackground(std::uint32_t rgb) noexcept {
    return (rgb & 0xFFFFFFu) == 0x000000u ? 0xFFFFFFu : (rgb & 0xFFFFFFu);
}

std::uint32_t AdaptInkForBackground(std::uint32_t rgb, bool dark) noexcept {
    return dark ? AdaptInkForDarkBackground(rgb) : AdaptInkForLightBackground(rgb);
}

}
