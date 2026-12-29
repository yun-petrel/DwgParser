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
