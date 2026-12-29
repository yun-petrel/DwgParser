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

#include "dwg/rendering/shx_font.hpp"

namespace dwg::rendering {

struct ShxTextSeg {
    std::string text;
    const ShxFont* main_font = nullptr;
    const ShxFont* big_font = nullptr;
    double cap_px = 0.0;
    double wf = 1.0;
    double oblique = 0.0;
};

struct ShxTextGlyph {
    std::vector<std::vector<double>> strokes;
    double advance = 0.0;
    bool filled = false;
    bool complex = false;
};

struct ShxTextShapes {

    static constexpr double kEmFactor = 1.0 / 0.7163;

    static constexpr double kPitchFactor = 5.0 / 3.0;

    static constexpr double kViewerAtLeastK = 1.1;

    [[nodiscard]] static double LinePitch(double char_height, double line_gap_factor);

    [[nodiscard]] static double BlockHeight(double pitch, double em, int line_count);

    [[nodiscard]] static const ShxFont* Pick(const ShxFont* main_font,
                                             const ShxFont* big_font, char32_t ch);

    [[nodiscard]] static bool Covers(const ShxFont* main_font, const ShxFont* big_font,
                                     std::string_view text);

    [[nodiscard]] static double MissingAdvance(const ShxFont& font);

    [[nodiscard]] static double CharAdvance(const ShxFont* main_font, const ShxFont* big_font,
                                            char32_t ch, double cap_px, double wf);

    [[nodiscard]] static double Measure(const ShxTextSeg& seg);

    [[nodiscard]] static std::vector<char32_t> DecodeUtf8(std::string_view text);

    [[nodiscard]] static std::string SanitizeText(std::string_view raw);

    [[nodiscard]] static std::vector<std::vector<double>> Strokes(const ShxTextSeg& seg);

    [[nodiscard]] static std::vector<ShxTextGlyph> Glyphs(const ShxTextSeg& seg);
};

}
