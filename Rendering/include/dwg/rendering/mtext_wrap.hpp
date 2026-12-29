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

#include <string>
#include <string_view>

#include "dwg/rendering/draw_device.hpp"
#include "dwg/rendering/mtext_parser.hpp"
#include "dwg/rendering/shx_text_shapes.hpp"

namespace dwg::rendering {

struct MTextWrap {

    static constexpr double kCjkSquareAdvance = 1.30;

    static constexpr double kCjkWrapEmFactor = 1.42;

    static constexpr double kCjkEmFactor = 1.4483;

    [[nodiscard]] static std::string Wrap(std::string_view raw, double rect_width,
                                          double base_em, const ShxFont* shx_main,
                                          const ShxFont* shx_big);

    [[nodiscard]] static double WrapEm(double em_factor, double height,
                                       std::string_view raw, bool style_unknown);

    [[nodiscard]] static std::string Apply(const TextRequest& text);

    [[nodiscard]] static bool AllFullWidth(std::string_view s);
};

}
