#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace dwg::api {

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

[[nodiscard]] DwgVersion MinimumSupportedVersion() noexcept;
[[nodiscard]] std::array<DwgVersion, 6> SupportedVersions() noexcept;
[[nodiscard]] bool IsSupportedVersion(DwgVersion v) noexcept;
[[nodiscard]] bool IsR2000(DwgVersion v) noexcept;
[[nodiscard]] bool IsR2004Plus(DwgVersion v) noexcept;
[[nodiscard]] bool IsR2007Plus(DwgVersion v) noexcept;
[[nodiscard]] bool IsR2010Plus(DwgVersion v) noexcept;
[[nodiscard]] std::string GetVersionName(DwgVersion v);
[[nodiscard]] std::string GetVersionLabel(DwgVersion v);
[[nodiscard]] std::string ToSignatureString(DwgVersion v);

[[nodiscard]] bool TryParseVersion(std::string_view text, DwgVersion& out) noexcept;

[[nodiscard]] bool VersionMirrorIsInIsomorphicWithCore() noexcept;

}
