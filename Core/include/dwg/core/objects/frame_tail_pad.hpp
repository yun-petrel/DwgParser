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

#include <cstdlib>

#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

inline bool TargetPadsWithOne(DwgVersion target) {

    if (std::getenv("DWG_PAD_ZERO") != nullptr) return false;
    if (std::getenv("DWG_PAD_LEGACY") != nullptr) {
        return target == DwgVersion::kAc1015 || target == DwgVersion::kAc1021;
    }
    (void)target;
    return true;
}

inline void AlignByTargetPad(io::BitWriter& w, DwgVersion target) {
    const bool pad_one = TargetPadsWithOne(target);
    while ((w.BitPosition() & 7) != 0) w.WriteB(pad_one);
}

}
