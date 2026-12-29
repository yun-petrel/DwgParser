#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace dwg::core {

enum class DwgVersion : std::uint16_t {
    kUnknown = 0,

    kAc1006 = 0x1006,
    kAc1009 = 0x1009,
    kAc1012 = 0x1012,
    kAc1014 = 0x1014,

    kAc1015 = 0x1015,
    kAc1018 = 0x1018,
    kAc1021 = 0x1021,
    kAc1024 = 0x1024,
    kAc1027 = 0x1027,
    kAc1032 = 0x1032,
};

inline constexpr DwgVersion kMinimumSupported = DwgVersion::kAc1015;

[[nodiscard]] constexpr bool IsSupportedVersion(DwgVersion v) noexcept {
    return static_cast<std::uint16_t>(v) >= static_cast<std::uint16_t>(kMinimumSupported);
}

[[nodiscard]] constexpr bool IsR2004Plus(DwgVersion v) noexcept {
    return static_cast<std::uint16_t>(v) >= static_cast<std::uint16_t>(DwgVersion::kAc1018);
}

[[nodiscard]] constexpr bool IsR2007Plus(DwgVersion v) noexcept {
    return static_cast<std::uint16_t>(v) >= static_cast<std::uint16_t>(DwgVersion::kAc1021);
}

[[nodiscard]] constexpr bool IsR2000(DwgVersion v) noexcept {
    return v == DwgVersion::kAc1015;
}

[[nodiscard]] constexpr bool IsR2010Plus(DwgVersion v) noexcept {
    return static_cast<std::uint16_t>(v) >= static_cast<std::uint16_t>(DwgVersion::kAc1024);
}

[[nodiscard]] std::string_view GetVersionName(DwgVersion v) noexcept;

[[nodiscard]] std::string_view VersionSignature(DwgVersion v) noexcept;

[[nodiscard]] DwgVersion ParseVersionSignature(std::string_view sig) noexcept;

[[nodiscard]] std::array<DwgVersion, 6> SupportedVersions() noexcept;

}
