#if defined(_MSC_VER) && !defined(_CRT_SECURE_NO_WARNINGS)
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "dwg/rendering/text_backend.hpp"

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <utility>
#include <vector>

#include "dwg/rendering/shx_font.hpp"
#include "dwg/rendering/shx_text_shapes.hpp"

namespace dwg::rendering {
namespace {

double WidthFactorOf(char32_t cp) noexcept {
    if (cp < 0x20) return 0.0;
    if (cp < 0x7F) return 0.5;
    if (cp >= 0x1100 && cp <= 0x115F) return 1.0;
    if (cp >= 0x2E80 && cp <= 0xA4CF) return 1.0;
    if (cp >= 0xAC00 && cp <= 0xD7A3) return 1.0;
    if (cp >= 0xF900 && cp <= 0xFAFF) return 1.0;
    if (cp >= 0xFF00 && cp <= 0xFF60) return 1.0;
    return 0.5;
}

const ShxFont* BuiltinCjkFont() {
    static const std::shared_ptr<const ShxFont> font = ShxBuiltinFonts::Load("gbcbig.shx");
    return font.get();
}

const ShxFont* BuiltinLatinFont() {
    static const std::shared_ptr<const ShxFont> font = ShxBuiltinFonts::Load("txt.shx");
    return font.get();
}

bool AppendStrokesFrom(const ShxFont* font, char32_t cp, double cap_px, double width_factor,
                       double fit_advance, std::vector<std::vector<dwg::core::Vec2>>* out) {
    if (font == nullptr || cap_px <= 0.0 || out == nullptr) return false;
    if (!font->HasChar(cp)) return false;
    const auto glyph = font->DecodeChar(cp);
    if (glyph == nullptr) return false;
    const double sy = cap_px / static_cast<double>(std::max(1, font->Above()));
    const double sx = (fit_advance > 0.0 && glyph->advance > 0.0)
                          ? fit_advance / glyph->advance
                          : sy * width_factor;
    bool any = false;
    for (const auto& stroke : glyph->strokes) {
        const std::size_t n = stroke.size() / 2;
        if (n < 2) continue;
        std::vector<dwg::core::Vec2> pts(n);
        for (std::size_t i = 0; i < n; ++i) {
            pts[i] = dwg::core::Vec2{stroke[2 * i] * sx, stroke[2 * i + 1] * sy};
        }
        out->push_back(std::move(pts));
        any = true;
    }
    return any;
}

bool AppendCjkFallbackStrokes(char32_t cp, double cap_px, double width_factor,
                              std::vector<std::vector<dwg::core::Vec2>>* out) {
    if (cp < 0x80) return false;
    return AppendStrokesFrom(BuiltinCjkFont(), cp, cap_px, width_factor, 0.0, out);
}

bool AppendBuiltinGlyphStrokes(char32_t cp, double cap_px, double advance_px,
                               std::vector<std::vector<dwg::core::Vec2>>* out) {
    return AppendStrokesFrom(BuiltinLatinFont(), cp, cap_px, 1.0, advance_px, out);
}

}

double ShxTextBackend::MeasureWidth(std::string_view text, double height) const {
    if (main_font_ == nullptr && big_font_ == nullptr)
        return TextBackend::EstimateWidth(text, height);
    ShxTextSeg seg;
    seg.text = std::string(text);
    seg.main_font = main_font_.get();
    seg.big_font = big_font_.get();
    seg.cap_px = height;
    seg.wf = width_factor_;
    return ShxTextShapes::Measure(seg);
}

GlyphOutline ShxTextBackend::GetGlyph(char32_t codepoint, double height) const {
    GlyphOutline g;
    const double shear = std::isfinite(oblique_) ? std::tan(oblique_) : 0.0;
    const auto apply_shear = [&] {
        if (shear == 0.0) return;
        for (auto& pl : g.polylines)
            for (auto& p : pl) p.x += p.y * shear;
    };
    const ShxFont* font =
        ShxTextShapes::Pick(main_font_.get(), big_font_.get(), codepoint);
    if (font == nullptr || height <= 0.0) {

        const double w = font != nullptr
                             ? ShxTextShapes::MissingAdvance(*font) *
                                   (height / static_cast<double>(std::max(1, font->Above()))) *
                                   width_factor_
                             : height * 0.5;
        g.advance = w;

        if (AppendCjkFallbackStrokes(codepoint, height, width_factor_, &g.polylines))
            g.complex = true;
        apply_shear();
        return g;
    }
    const auto glyph = font->DecodeChar(codepoint);
    const double f_scale = height / static_cast<double>(std::max(1, font->Above()));
    if (glyph != nullptr) {

        g.filled = false;
        g.complex = font->IsComplex();
        for (const auto& stroke : glyph->strokes) {
            const std::size_t n = stroke.size() / 2;
            if (n < 2) continue;
            std::vector<dwg::core::Vec2> pts(n);
            for (std::size_t i = 0; i < n; ++i) {
                pts[i] = dwg::core::Vec2{stroke[2 * i] * f_scale * width_factor_,
                                         stroke[2 * i + 1] * f_scale};
            }
            g.polylines.push_back(std::move(pts));
        }
        g.advance = glyph->advance * f_scale * width_factor_;
    } else {
        g.advance = ShxTextShapes::MissingAdvance(*font) * f_scale * width_factor_;
        if (AppendCjkFallbackStrokes(codepoint, height, width_factor_, &g.polylines))
            g.complex = true;
    }
    apply_shear();
    return g;
}

double TextBackend::EstimateWidth(std::string_view text, double height) {
    double w = 0.0;
    for (const char32_t cp : ShxTextShapes::DecodeUtf8(text)) w += WidthFactorOf(cp) * height;
    return w;
}

std::unique_ptr<TextBackend> TextBackend::CreateDefault() {

    if (const char* ttf = std::getenv("DWG_TTF_FONT"); ttf != nullptr && *ttf != '\0') {
        if (auto font = TtfFont::LoadFromFile(ttf)) {
            return std::make_unique<TtfTextBackend>(std::move(font));
        }
    }
    return std::make_unique<StrokeTextBackend>();
}

double StrokeTextBackend::MeasureWidth(std::string_view text, double height) const {
    return TextBackend::EstimateWidth(text, height);
}

GlyphOutline StrokeTextBackend::GetGlyph(char32_t codepoint, double height) const {
    GlyphOutline g;
    g.advance = WidthFactorOf(codepoint) * height;
    if (height <= 0.0) return g;

    if (codepoint < 0x21) return g;

    if (AppendBuiltinGlyphStrokes(codepoint, height, g.advance, &g.polylines)) return g;
    if (codepoint > 0x7E) {

        if (AppendCjkFallbackStrokes(codepoint, height, 1.0, &g.polylines)) g.complex = true;
        return g;
    }

    const double w = g.advance;
    const double h = height;
    g.polylines.push_back({{0.0, 0.0}, {w, 0.0}, {w, h}, {0.0, h}, {0.0, 0.0}});
    g.polylines.push_back({{0.0, 0.0}, {w, h}});
    return g;
}

double TtfTextBackend::MeasureWidth(std::string_view text, double height) const {
    if (!font_ || height <= 0.0) return TextBackend::EstimateWidth(text, height);
    double w = 0.0;
    for (const char32_t cp : ShxTextShapes::DecodeUtf8(text)) w += Advance(cp, height);
    return w;
}

double TtfTextBackend::Advance(char32_t codepoint, double height) const {
    if (!font_ || height <= 0.0) return 0.0;
    const double scale =
        height * em_factor_ / static_cast<double>(std::max<int>(1, font_->units_per_em()));
    const double fallback = static_cast<double>(font_->units_per_em()) * 0.5;
    const double advance = static_cast<double>(font_->AdvanceUnits(codepoint));
    return (advance > 0.0 ? advance : fallback) * scale * width_factor_;
}

GlyphOutline TtfTextBackend::GetGlyph(char32_t codepoint, double height) const {
    GlyphOutline out;
    if (!font_ || height <= 0.0) {
        out.advance = height > 0.0 ? height * 0.5 : 0.0;
        return out;
    }
    const double scale =
        height * em_factor_ / static_cast<double>(std::max<int>(1, font_->units_per_em()));
    const double shear = std::isfinite(oblique_) ? std::tan(oblique_) : 0.0;
    const auto tg = font_->Glyph(font_->GlyphIndex(codepoint));
    for (const auto& contour : tg.contours) {
        std::vector<dwg::core::Vec2> pts;
        pts.reserve(contour.size());
        for (const auto& p : contour) {
            const double y = p.second * scale;
            pts.push_back(dwg::core::Vec2{p.first * scale * width_factor_ + y * shear, y});
        }
        out.polylines.push_back(std::move(pts));
    }
    const double fallback = static_cast<double>(font_->units_per_em()) * 0.5;
    const double advance = static_cast<double>(font_->AdvanceUnits(codepoint));
    out.advance = (advance > 0.0 ? advance : fallback) * scale * width_factor_;
    return out;
}

TtfFallbackTextBackend::TtfFallbackTextBackend(std::shared_ptr<const TtfFont> primary,
                                               double primary_em_factor,
                                               std::shared_ptr<const TtfFont> cjk,
                                               double cjk_em_factor, double width_factor,
                                               double oblique_angle)
    : primary_(std::move(primary), primary_em_factor, width_factor, oblique_angle) {
    if (cjk != nullptr)
        cjk_ = std::make_unique<TtfTextBackend>(std::move(cjk), cjk_em_factor, width_factor,
                                                oblique_angle);
}

const TtfTextBackend& TtfFallbackTextBackend::Pick(char32_t codepoint) const {
    if (primary_.HasGlyph(codepoint) || cjk_ == nullptr) return primary_;
    return *cjk_;
}

double TtfFallbackTextBackend::MeasureWidth(std::string_view text, double height) const {
    if (height <= 0.0) return 0.0;
    double w = 0.0;
    for (const char32_t cp : ShxTextShapes::DecodeUtf8(text)) w += Pick(cp).Advance(cp, height);
    return w;
}

GlyphOutline TtfFallbackTextBackend::GetGlyph(char32_t codepoint, double height) const {
    return Pick(codepoint).GetGlyph(codepoint, height);
}

}
