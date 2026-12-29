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

#include <cstdint>

#include "dwg/core/version.hpp"

namespace dwg::core::format {

struct TargetShape {
    DwgVersion version = DwgVersion::kAc1015;
    bool r2000 = false;
    bool r2004_plus = false;
    bool r2007_plus = false;
    bool r2010_plus = false;
    bool r2013_plus = false;

    bool unicode_strings = false;

    std::uint16_t legacy_codepage = 0;

    [[nodiscard]] static TargetShape ForVersion(DwgVersion version,
                                                std::uint16_t legacy_codepage = 0) noexcept {
        TargetShape t;
        t.version = version;
        t.r2000 = IsR2000(version);
        t.r2004_plus = IsR2004Plus(version);
        t.r2007_plus = IsR2007Plus(version);
        t.r2010_plus = IsR2010Plus(version);
        t.r2013_plus = version == DwgVersion::kAc1027 || version == DwgVersion::kAc1032;
        t.unicode_strings = t.r2007_plus;
        t.legacy_codepage = t.r2007_plus ? 0 : legacy_codepage;
        return t;
    }
};

}
