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

#include <algorithm>
#include <cstdint>
#include <limits>
#include <memory>
#include <string_view>

#include "dwg/rendering/shx_text_shapes.hpp"
#include "dwg/rendering/style_ttf_fonts.hpp"
#include "dwg/rendering/text_backend.hpp"
#include "dwg/rendering/text_layout.hpp"
#include "dwg/rendering/ttf_font.hpp"

namespace dwg::rendering::detail {

inline void MirrorByGenerationFlags(double& lx, double& ly, std::int16_t flags) noexcept {
    if ((flags & 2) != 0) lx = -lx;
    if ((flags & 4) != 0) ly = -ly;
}

struct InkSpan {
    bool has = false;
    double lo = 0.0;
    double hi = 0.0;
};

inline void AddInkX(InkSpan& span, double x) {
    if (!span.has) {
        span.has = true;
        span.lo = x;
        span.hi = x;
        return;
    }
    span.lo = std::min(span.lo, x);
    span.hi = std::max(span.hi, x);
}

inline void AddGlyphInk(InkSpan& span, const GlyphOutline& glyph, double origin_x) {
    for (const auto& pl : glyph.polylines) {
        for (const auto& p : pl) AddInkX(span, origin_x + p.x);
    }
}

inline InkSpan MeasureInkSpan(const TextBackend& backend, std::string_view text, double height) {
    InkSpan span;
    double x = 0.0;
    for (const char32_t cp : ShxTextShapes::DecodeUtf8(text)) {
        const GlyphOutline glyph = backend.GetGlyph(cp, height);
        AddGlyphInk(span, glyph, x);
        x += glyph.advance;
    }
    return span;
}

inline double InkAlignCursor(const InkSpan& span, std::uint8_t h_align, double fallback_width) {
    if (!span.has) return LineCursor(h_align, fallback_width);
    if (h_align == 1 || h_align == 4) return -(span.lo + span.hi) * 0.5;
    if (h_align == 2) return -span.hi;
    return -span.lo;
}

inline double TtfCapEmFactor(const TtfFont& font, char32_t probe) {
    const auto glyph = font.Glyph(font.GlyphIndex(probe));
    double hi = -std::numeric_limits<double>::infinity();
    for (const auto& contour : glyph.contours) {
        for (const auto& p : contour) hi = std::max(hi, p.second);
    }
    if (!(hi > 0.0)) return 1.0;
    return static_cast<double>(font.units_per_em()) / hi;
}

inline char32_t TtfCapProbe(const TtfFont& font) {
    if (font.GlyphIndex(U'A') != 0) return U'A';
    if (font.GlyphIndex(U'H') != 0) return U'H';
    return U'\u56FD';
}

inline std::unique_ptr<TtfFallbackTextBackend> MakeTtfFallbackBackend(
    const std::shared_ptr<const TtfFont>& primary,
    const std::shared_ptr<const TtfFont>& cjk, double width_factor,
    bool svg_em_one = false, double oblique_angle = 0.0) {
    if (primary == nullptr) return nullptr;
    const char32_t primary_probe = TtfCapProbe(*primary);
    const double primary_factor =
        svg_em_one ? 1.0 : TtfCapEmFactor(*primary, primary_probe);
    double cjk_factor = 1.0;
    if (!svg_em_one && cjk != nullptr) {
        cjk_factor = TtfCapEmFactor(*cjk, TtfCapProbe(*cjk));
    }
    return std::make_unique<TtfFallbackTextBackend>(primary, primary_factor, cjk,
                                                    cjk_factor, width_factor, oblique_angle);
}

}
