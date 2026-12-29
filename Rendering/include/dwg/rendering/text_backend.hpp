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

#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "dwg/core/model/geometry.hpp"
#include "dwg/rendering/draw_device.hpp"
#include "dwg/rendering/shx_font.hpp"
#include "dwg/rendering/shx_text_shapes.hpp"
#include "dwg/rendering/ttf_font.hpp"

namespace dwg::rendering {

struct GlyphOutline {

    std::vector<std::vector<dwg::core::Vec2>> polylines;

    double advance = 0.0;

    bool filled = false;

    bool complex = false;
};

class TextBackend {
public:
    virtual ~TextBackend() = default;

    [[nodiscard]] virtual double MeasureWidth(std::string_view text, double height) const = 0;

    [[nodiscard]] virtual GlyphOutline GetGlyph(char32_t codepoint, double height) const = 0;

    [[nodiscard]] virtual std::string_view Name() const noexcept = 0;

    [[nodiscard]] static std::unique_ptr<TextBackend> CreateDefault();

    [[nodiscard]] static double EstimateWidth(std::string_view text, double height);
};

class ShxTextBackend final : public TextBackend {
public:
    ShxTextBackend() = default;
    ShxTextBackend(std::shared_ptr<const ShxFont> main_font,
                   std::shared_ptr<const ShxFont> big_font, double width_factor = 1.0,
                   double oblique_angle = 0.0)
        : main_font_(std::move(main_font)), big_font_(std::move(big_font)),
          width_factor_(width_factor > 0 ? width_factor : 1.0),
          oblique_(std::isfinite(oblique_angle) ? oblique_angle : 0.0) {}

    [[nodiscard]] bool Covers(std::string_view text) const {
        return ShxTextShapes::Covers(main_font_.get(), big_font_.get(), text);
    }

    [[nodiscard]] double MeasureWidth(std::string_view text, double height) const override;
    [[nodiscard]] GlyphOutline GetGlyph(char32_t codepoint, double height) const override;
    [[nodiscard]] std::string_view Name() const noexcept override { return "ShxTextBackend"; }

    [[nodiscard]] const ShxFont* MainFont() const noexcept { return main_font_.get(); }
    [[nodiscard]] const ShxFont* BigFont() const noexcept { return big_font_.get(); }

private:
    std::shared_ptr<const ShxFont> main_font_;
    std::shared_ptr<const ShxFont> big_font_;
    double width_factor_ = 1.0;
    double oblique_ = 0.0;
};

class StrokeTextBackend final : public TextBackend {
public:
    [[nodiscard]] double MeasureWidth(std::string_view text, double height) const override;
    [[nodiscard]] GlyphOutline GetGlyph(char32_t codepoint, double height) const override;
    [[nodiscard]] std::string_view Name() const noexcept override { return "StrokeTextBackend"; }
};

class TtfTextBackend final : public TextBackend {
public:

    explicit TtfTextBackend(std::shared_ptr<const TtfFont> font, double em_factor = 1.0,
                            double width_factor = 1.0, double oblique_angle = 0.0)
        : font_(std::move(font)), em_factor_(em_factor > 0.0 ? em_factor : 1.0),
          width_factor_(width_factor > 0.0 ? width_factor : 1.0),
          oblique_(std::isfinite(oblique_angle) ? oblique_angle : 0.0) {}

    [[nodiscard]] double MeasureWidth(std::string_view text, double height) const override;
    [[nodiscard]] GlyphOutline GetGlyph(char32_t codepoint, double height) const override;
    [[nodiscard]] std::string_view Name() const noexcept override { return "TtfTextBackend"; }

    [[nodiscard]] const TtfFont* Font() const noexcept { return font_.get(); }
    [[nodiscard]] bool HasGlyph(char32_t codepoint) const noexcept {
        return font_ != nullptr && font_->GlyphIndex(codepoint) != 0;
    }

    [[nodiscard]] double Advance(char32_t codepoint, double height) const;

private:
    std::shared_ptr<const TtfFont> font_;
    double em_factor_ = 1.0;
    double width_factor_ = 1.0;
    double oblique_ = 0.0;
};

class TtfFallbackTextBackend final : public TextBackend {
public:
    TtfFallbackTextBackend(std::shared_ptr<const TtfFont> primary, double primary_em_factor,
                           std::shared_ptr<const TtfFont> cjk, double cjk_em_factor,
                           double width_factor = 1.0, double oblique_angle = 0.0);

    [[nodiscard]] double MeasureWidth(std::string_view text, double height) const override;
    [[nodiscard]] GlyphOutline GetGlyph(char32_t codepoint, double height) const override;
    [[nodiscard]] std::string_view Name() const noexcept override {
        return "TtfFallbackTextBackend";
    }

private:
    [[nodiscard]] const TtfTextBackend& Pick(char32_t codepoint) const;

    TtfTextBackend primary_;
    std::unique_ptr<TtfTextBackend> cjk_;
};

}
