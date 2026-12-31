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

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/model/geometry.hpp"

namespace dwg::rendering {

enum class PointMarker : std::uint8_t {
    kDot = 0,
    kBlank = 1,
    kCross = 2,
    kX = 3,
    kBar = 4,
    kCircle = 32,
    kCircleBlank = 33,
    kCircleCross = 34,
    kCircleX = 35,
    kCircleBar = 36,
    kSquare = 64,
    kSquareBlank = 65,
    kSquareCross = 66,
    kSquareX = 67,
    kSquareBar = 68,
    kDouble = 96,
    kDoubleBlank = 97,
    kDoubleCross = 98,
    kDoubleX = 99,
    kDoubleBar = 100,
};

enum class PointMarkerInner : std::uint8_t {
    kDot = 0,
    kBlank = 1,
    kPlus = 2,
    kX = 3,
    kBar = 4,
};

[[nodiscard]] inline PointMarker PointMarkerFromPdmode(int pdmode) noexcept {
    switch (pdmode) {
        case 0: return PointMarker::kDot;
        case 1: return PointMarker::kBlank;
        case 2: return PointMarker::kCross;
        case 3: return PointMarker::kX;
        case 4: return PointMarker::kBar;
        case 32: return PointMarker::kCircle;
        case 33: return PointMarker::kCircleBlank;
        case 34: return PointMarker::kCircleCross;
        case 35: return PointMarker::kCircleX;
        case 36: return PointMarker::kCircleBar;
        case 64: return PointMarker::kSquare;
        case 65: return PointMarker::kSquareBlank;
        case 66: return PointMarker::kSquareCross;
        case 67: return PointMarker::kSquareX;
        case 68: return PointMarker::kSquareBar;
        case 96: return PointMarker::kDouble;
        case 97: return PointMarker::kDoubleBlank;
        case 98: return PointMarker::kDoubleCross;
        case 99: return PointMarker::kDoubleX;
        case 100: return PointMarker::kDoubleBar;
        default: return PointMarker::kDot;
    }
}

[[nodiscard]] inline int PointMarkerCode(PointMarker marker) noexcept {
    return static_cast<int>(marker);
}

[[nodiscard]] inline bool PointMarkerHasCircle(PointMarker marker) noexcept {
    const int v = PointMarkerCode(marker);
    return (v >= 32 && v <= 36) || (v >= 96 && v <= 100);
}

[[nodiscard]] inline bool PointMarkerHasSquare(PointMarker marker) noexcept {
    const int v = PointMarkerCode(marker);
    return (v >= 64 && v <= 68) || (v >= 96 && v <= 100);
}

[[nodiscard]] inline PointMarkerInner PointMarkerInnerOf(PointMarker marker) noexcept {
    const int v = PointMarkerCode(marker);
    if (v >= 0 && v <= 4) return static_cast<PointMarkerInner>(v);
    if (v >= 32 && v <= 36) return static_cast<PointMarkerInner>(v - 32);
    if (v >= 64 && v <= 68) return static_cast<PointMarkerInner>(v - 64);
    if (v >= 96 && v <= 100) return static_cast<PointMarkerInner>(v - 96);
    return PointMarkerInner::kDot;
}

struct Viewport {
    dwg::core::Box3 world_bounds;
    double output_width = 0.0;
    double output_height = 0.0;

    double scale = 0.0;
};

struct StrokeStyle {

    std::uint32_t color = 0;

    double width = 0.0;

    int width_px = 0;

    std::vector<double> dash_pattern;

    bool by_layer = true;
};

struct GradientStop {
    double shift = 0.0;
    std::uint32_t color = 0;
};

struct FillStyle {
    std::uint32_t color = 0;

    bool stroked = false;

    bool none = true;

    double opacity = 1.0;

    int stop_count = 0;
    GradientStop stops[2]{};

    double gradient_angle = 0.0;

    [[nodiscard]] static FillStyle NoFill() noexcept { return FillStyle{}; }

    [[nodiscard]] static FillStyle Solid(std::uint32_t color, bool stroked,
                                         double opacity = 1.0) noexcept {
        FillStyle f;
        f.none = false;
        f.color = color;
        f.stroked = stroked;
        f.opacity = opacity;
        return f;
    }

    [[nodiscard]] static FillStyle LinearGradient(const GradientStop& a, const GradientStop& b,
                                                  double angle_deg) {
        FillStyle f;
        f.none = false;
        f.stop_count = 2;
        f.stops[0] = a;
        f.stops[1] = b;
        f.gradient_angle = angle_deg;
        return f;
    }
};

struct PathSeg {
    enum class Kind : std::uint8_t {
        kMove,
        kLine,
        kArc,
    };
    Kind kind = Kind::kLine;
    dwg::core::Vec2 point{};
    double radius = 0.0;
    double start_angle = 0.0;
    double end_angle = 0.0;
};

struct TextRequest {
    std::string text;
    dwg::core::Vec2 anchor{};
    double height = 1.0;
    double rotation = 0.0;
    std::uint32_t color = 0;

    std::uint8_t horizontal_align = 0;

    std::uint8_t vertical_align = 0;

    double line_gap = 1.0;

    double rect_width = 0.0;

    double width_factor = 1.0;
    double oblique_angle = 0.0;

    bool mirrored_x = false;
    bool mirrored_y = false;

    std::shared_ptr<const class ShxFont> main_font;
    std::shared_ptr<const class ShxFont> big_font;

    std::shared_ptr<const class TtfFont> ttf_font;
    std::shared_ptr<const class TtfFont> ttf_cjk_font;

    std::string font_family;

    int stroke_width_px = 0;

    bool strike_through = false;
    bool underline = false;

    bool align_horizontal_to_ink = false;

    std::int16_t generation_flags = 0;
};

class DrawDevice {
public:
    virtual ~DrawDevice() = default;

    virtual void BeginPass(const Viewport& viewport) = 0;

    virtual void EndPass() = 0;

    virtual void PushClipRect(const dwg::core::Vec2& corner_a, const dwg::core::Vec2& corner_b) {
        (void)corner_a;
        (void)corner_b;
    }

    virtual void PopClip() {}

    virtual void DrawLine(const dwg::core::Vec2& a, const dwg::core::Vec2& b,
                          const StrokeStyle& stroke) = 0;

    virtual void DrawRect(const dwg::core::Vec2& corner_a, const dwg::core::Vec2& corner_b,
                          const StrokeStyle& stroke) = 0;

    virtual void DrawArc(const dwg::core::Vec2& center, double radius, double start_angle,
                         double end_angle, const StrokeStyle& stroke) = 0;

    virtual void DrawCircle(const dwg::core::Vec2& center, double radius,
                            const StrokeStyle& stroke, const FillStyle& fill) = 0;

    virtual void DrawPointMarker(const dwg::core::Vec2& center, const StrokeStyle& stroke,
                                 const FillStyle& fill, double radius_world = 0.0) {
        DrawCircle(center, radius_world, stroke, fill);
    }

    virtual void DrawPolyline(std::span<const dwg::core::Vec2> points, bool closed,
                              const StrokeStyle& stroke, const FillStyle& fill) = 0;

    virtual void FillPolygon(std::span<const dwg::core::Vec2> ring, const FillStyle& fill) = 0;

    virtual void FillPolygonWithHoles(std::span<const std::vector<dwg::core::Vec2>> rings,
                                      const FillStyle& fill);

    virtual void DrawPath(std::span<const PathSeg> segs, bool closed, const StrokeStyle& stroke,
                          const FillStyle& fill) = 0;

    virtual void DrawTextA(const TextRequest& text) = 0;
    virtual void DrawTextW(const TextRequest& text) = 0;
#ifndef DrawText
    virtual void DrawText(const TextRequest& text) { DrawTextA(text); }
#endif
};

}
