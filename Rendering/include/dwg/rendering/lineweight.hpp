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

namespace dwg::rendering {

class Lineweight {
public:

    static constexpr int kByLayer = -1;

    static constexpr int kByBlock = -2;

    static constexpr int kDefault = -3;

    static constexpr double kDefaultPixelsPerMillimetre = 200.0 / 25.4;

    [[nodiscard]] static int HundredthsMm(int raw_code) noexcept;

    [[nodiscard]] static bool IsInherited(int hundredths_mm) noexcept;

    [[nodiscard]] static int Pixels(int hundredths_mm, double pixels_per_millimetre) noexcept;
};

}
