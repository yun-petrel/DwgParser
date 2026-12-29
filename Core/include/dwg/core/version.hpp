// DwgParser - Copyright (C) 2026 yun-petrel
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as published
// by the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.
//
// SPDX-License-Identifier: AGPL-3.0-or-later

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
