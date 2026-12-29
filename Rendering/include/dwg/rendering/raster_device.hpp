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
#include <span>
#include <string>
#include <vector>

#include "dwg/rendering/draw_device.hpp"
#include "dwg/rendering/mtext_parser.hpp"
#include "dwg/rendering/text_backend.hpp"
#include "dwg/rendering/view_transform.hpp"

namespace dwg::rendering {

class RasterDevice final : public DrawDevice {
public:
    RasterDevice(int width, int height);

    void SetDarkBackground(bool dark) noexcept;
    [[nodiscard]] bool DarkBackground() const noexcept { return dark_; }

    void SetLineweightDisplay(bool on) noexcept;
    [[nodiscard]] bool LineweightDisplay() const noexcept { return lineweight_display_; }

    void SetPointMarker(PointMarker marker) noexcept;
    [[nodiscard]] PointMarker PointMarkerStyle() const noexcept { return point_marker_; }

    void DrawPointMarker(const dwg::core::Vec2& center, const StrokeStyle& stroke,
                         const FillStyle& fill, double radius_world = 0.0);

    void BeginPass(const Viewport& viewport) override;
    void EndPass() override;

    void PushClipRect(const dwg::core::Vec2& corner_a,
                      const dwg::core::Vec2& corner_b) override;
    void PopClip() override;

    void DrawLine(const dwg::core::Vec2& a, const dwg::core::Vec2& b,
                  const StrokeStyle& stroke) override;
    void DrawRect(const dwg::core::Vec2& corner_a, const dwg::core::Vec2& corner_b,
                  const StrokeStyle& stroke) override;
    void DrawArc(const dwg::core::Vec2& center, double radius, double start_angle,
                 double end_angle, const StrokeStyle& stroke) override;
    void DrawCircle(const dwg::core::Vec2& center, double radius, const StrokeStyle& stroke,
                    const FillStyle& fill) override;
    void DrawPolyline(std::span<const dwg::core::Vec2> points, bool closed,
                      const StrokeStyle& stroke, const FillStyle& fill) override;
    void FillPolygon(std::span<const dwg::core::Vec2> ring, const FillStyle& fill) override;

    void FillPolygonWithHoles(std::span<const std::vector<dwg::core::Vec2>> rings,
                              const FillStyle& fill) override;
    void DrawPath(std::span<const PathSeg> segs, bool closed, const StrokeStyle& stroke,
                  const FillStyle& fill) override;

    void DrawText(const TextRequest& text) override;
#ifndef DrawText
    void DrawTextA(const TextRequest& text) override;
#endif
    void DrawTextW(const TextRequest& text) override { DrawTextA(text); }

    [[nodiscard]] int Width() const noexcept { return width_; }
    [[nodiscard]] int Height() const noexcept { return height_; }

    [[nodiscard]] std::size_t ElementCount() const noexcept { return element_count_; }

    [[nodiscard]] std::size_t InkPixels() const noexcept { return ink_pixels_; }

    [[nodiscard]] const std::vector<std::uint8_t>& Rgb() const noexcept { return rgb_; }

    [[nodiscard]] bool Balanced() const noexcept { return pass_open_ == false && pass_count_ > 0; }

private:

    struct Pt {
        double x = 0.0;
        double y = 0.0;
    };

    [[nodiscard]] Pt ToOutput(const dwg::core::Vec2& world) const noexcept;
    void ClearCanvas() noexcept;
    void Blend(int x, int y, std::uint32_t color, double coverage) noexcept;

    void StrokeSegment(const Pt& a, const Pt& b, std::uint32_t color, double half_width,
                       const std::vector<double>* dash, std::size_t* dash_idx = nullptr,
                       double* dash_phase = nullptr);

    void StrokePolyline(const std::vector<Pt>& pts, bool closed, std::uint32_t color,
                        double half_width, const std::vector<double>* dash);
    void FillRing(const std::vector<Pt>& ring, std::uint32_t color,
                  const FillStyle* gradient = nullptr, double opacity = 1.0);

    void FillRings(std::span<const std::vector<Pt>* const> rings, std::uint32_t color,
                   const FillStyle* gradient = nullptr, double opacity = 1.0);

    void FillRingsAA(std::span<const std::vector<Pt>* const> rings, std::uint32_t color);

    [[nodiscard]] double HalfWidth(double world_width) const noexcept;

    [[nodiscard]] double StrokeHalfWidth(const StrokeStyle& stroke) const noexcept;

    void DashToPixels(const StrokeStyle& stroke, std::vector<double>& out) const;

    void DrawTextLegacy(const TextRequest& text);

    void DrawShxTextRuns(const TextRequest& text, const std::vector<MTextLine>& lines);

    void DrawTextRunsFallback(const TextRequest& text, const std::vector<MTextLine>& lines);

    int width_ = 0;
    int height_ = 0;
    std::vector<std::uint8_t> rgb_;
    ViewTransform transform_;
    Viewport viewport_;
    std::unique_ptr<TextBackend> text_ = TextBackend::CreateDefault();
    std::size_t element_count_ = 0;
    std::size_t ink_pixels_ = 0;
    bool pass_open_ = false;
    int pass_count_ = 0;

    bool dark_ = false;

    bool lineweight_display_ = true;
    PointMarker point_marker_ = PointMarker::kDot;
    std::uint32_t paper_rgb_ = 0xFFFFFFu;
    std::uint32_t default_ink_ = 0x000000u;

    struct ClipRect {
        int min_x = 0;
        int min_y = 0;
        int max_x = 0;
        int max_y = 0;
    };
    std::vector<ClipRect> clip_stack_;
    ClipRect clip_;
};

}
