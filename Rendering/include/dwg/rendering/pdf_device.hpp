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

#include <cstddef>
#include <span>
#include <sstream>
#include <string>
#include <vector>

#include "dwg/rendering/draw_device.hpp"
#include "dwg/rendering/mtext_parser.hpp"
#include "dwg/rendering/text_backend.hpp"
#include "dwg/rendering/view_transform.hpp"

namespace dwg::rendering {

class PdfDevice final : public DrawDevice {
public:
    PdfDevice() = default;

    void SetDarkBackground(bool dark) noexcept { dark_ = dark; }
    [[nodiscard]] bool DarkBackground() const noexcept { return dark_; }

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
    void DrawCircle(const dwg::core::Vec2& center, double radius,
                    const StrokeStyle& stroke, const FillStyle& fill) override;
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

    [[nodiscard]] std::string Result() const;

    [[nodiscard]] std::string ContentStream() const { return content_.str(); }

    void SetCompression(bool on) noexcept { compress_ = on; }
    [[nodiscard]] bool CompressionEnabled() const noexcept { return compress_; }

    [[nodiscard]] std::size_t ElementCount() const noexcept { return element_count_; }

    [[nodiscard]] bool Balanced() const noexcept { return !pass_open_ && pass_count_ > 0; }

private:
    [[nodiscard]] static std::string Number(double v);
    [[nodiscard]] std::string Point(const dwg::core::Vec2& world) const;
    [[nodiscard]] static std::string Rgb(std::uint32_t color);
    void SetStrokeState(const StrokeStyle& stroke, std::uint32_t default_color);
    void SetFillState(const FillStyle& fill);

    void EmitArc(const dwg::core::Vec2& center_world, double radius_world, double start_angle,
                 double end_angle, bool move_to_start);
    void EmitTextStrokes(const TextRequest& text);

    void EmitShxRunStrokes(const TextRequest& text, const std::vector<MTextLine>& lines);

    void EmitFallbackRunStrokes(const TextRequest& text, const std::vector<MTextLine>& lines);
    void Paint(const FillStyle& fill);

    struct PendingShading {
        double coords[4] = {0.0, 0.0, 0.0, 0.0};
        double c0[3] = {0.0, 0.0, 0.0};
        double c1[3] = {0.0, 0.0, 0.0};
        double domain[2] = {0.0, 1.0};
    };

    [[nodiscard]] std::string RegisterShading(
        const FillStyle& fill,
        const std::vector<const std::vector<dwg::core::Vec2>*>& rings);

    int RegisterExtGState(double opacity);

    std::ostringstream content_;
    std::vector<PendingShading> shadings_;
    std::vector<double> ext_g_states_;

    bool dark_ = false;
    PointMarker point_marker_ = PointMarker::kDot;
    std::uint32_t default_ink_ = 0x000000u;
    ViewTransform transform_;
    Viewport viewport_;
    std::unique_ptr<TextBackend> text_ = TextBackend::CreateDefault();
    bool pass_open_ = false;
    bool compress_ = true;
    int clip_depth_ = 0;
    int pass_count_ = 0;
    std::size_t element_count_ = 0;
};

}
