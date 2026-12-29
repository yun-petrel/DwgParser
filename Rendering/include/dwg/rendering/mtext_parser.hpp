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
#include <vector>

namespace dwg::rendering {

struct MTextRun {
    std::string text;
    std::string font_spec;
    bool bold = false;
    bool italic = false;

    int charset = -1;

    int pitch_family = -1;
    bool underline = false;
    bool overline = false;
    bool strike_through = false;

    double height_scale = 1.0;

    bool has_absolute_height = false;
    double absolute_height = 0.0;

    bool has_width_factor = false;
    double width_factor = 1.0;

    bool has_oblique = false;
    double oblique_rad = 0.0;

    bool has_aci = false;
    int aci = 0;

    std::string stack_top;
    std::string stack_bottom;

    char stack_kind = 0;

    [[nodiscard]] bool IsStack() const noexcept { return stack_kind != 0; }
};

struct MTextLine {
    std::vector<MTextRun> runs;

    std::vector<double> tab_stops;

    int paragraph_align = -1;
};

struct MTextParser {

    [[nodiscard]] static std::vector<MTextLine> Parse(std::string_view raw);

    [[nodiscard]] static bool HasFormatting(const std::vector<MTextLine>& lines);

    [[nodiscard]] static bool IsNonShxRunFont(const std::string& font_spec);

    [[nodiscard]] static bool HasNonShxRunFont(std::string_view raw);

    [[nodiscard]] static std::string InlineStacks(std::string_view raw);
};

}
