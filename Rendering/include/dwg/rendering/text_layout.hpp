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

#include <cstddef>
#include <string>
#include <vector>

#include "dwg/rendering/draw_device.hpp"

namespace dwg::rendering {

struct TextLayout {

    std::vector<std::string> lines;
    double em = 0.0;
    double pitch = 0.0;
    double total_h = 0.0;

    double base0 = 0.0;

    [[nodiscard]] double Baseline(std::size_t li) const noexcept {
        return base0 - static_cast<double>(li) * pitch;
    }

    [[nodiscard]] bool BlankLine(std::size_t li) const noexcept;
};

[[nodiscard]] TextLayout LayoutText(const TextRequest& text, double h);

[[nodiscard]] double LineCursor(std::uint8_t h_align, double line_width);

}
