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

#include <memory>
#include <string>
#include <utility>

#include "dwg/rendering/shx_font.hpp"

namespace dwg::rendering {

struct StyleShxFonts {

    static constexpr const char* kDefaultFontFile = "txt.shx";

    static std::pair<std::shared_ptr<const ShxFont>, std::shared_ptr<const ShxFont>>
    Pair(const std::string& font_file, const std::string& bigfont_file);

    static std::string MainFile(const std::string& font_file);

    static std::shared_ptr<const ShxFont> FontFromShxRun(const std::string& content);
};

}
