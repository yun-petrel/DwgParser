#pragma once

#include <sstream>
#include <string>
#include <vector>

#include "dwg/rendering/draw_device.hpp"
#include "dwg/rendering/mtext_parser.hpp"
#include "dwg/rendering/view_transform.hpp"

namespace dwg::rendering {

class SvgDevice final : public DrawDevice {
public:
    SvgDevice() = default;

    void SetDarkBackground(bool dark) noexcept { dark_ = dark; }
    [[nodiscard]] bool DarkBackground() const noexcept { return dark_; }

    void SetPointMarker(PointMarker marker) noexcept;
    [[nodiscard]] PointMarker PointMarkerStyle() const noexcept { return point_marker_; }

    void DrawPointMarker(const dwg::core::Vec2& center, const StrokeStyle& stroke,
                         const FillStyle& fill, double radius_world = 0.0);

    void BeginPass(const Viewport& viewport) override;

    void PushClipRect(const dwg::core::Vec2& corner_a, const dwg::core::Vec2& corner_b) override;
    void PopClip() override;
    void EndPass() override;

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

    [[nodiscard]] std::string Result() const { return body_.str(); }

    [[nodiscard]] std::size_t ElementCount() const noexcept { return element_count_; }

    [[nodiscard]] bool Balanced() const noexcept { return pass_open_ == false && pass_count_ > 0; }

private:

    void WriteStroke(const StrokeStyle& stroke, double path_len = 0.0);
    void WriteFill(const FillStyle& fill);
    [[nodiscard]] std::string Number(double v) const;

    void DrawTextLegacy(const TextRequest& text);

    void DrawShxTextRuns(const TextRequest& text, const std::vector<MTextLine>& lines);

    void DrawTextMarkups(const TextRequest& text, const std::vector<MTextLine>& lines);

    [[nodiscard]] bool ShxCoversAllRuns(const std::vector<MTextLine>& lines,
                                        const TextRequest& text) const;

    std::ostringstream body_;

    std::ostringstream defs_;
    int gradient_count_ = 0;

    [[nodiscard]] std::string RegisterGradient(const FillStyle& fill);
    ViewTransform transform_;
    bool pass_open_ = false;
    int pass_count_ = 0;
    std::size_t element_count_ = 0;

    bool dark_ = false;
    std::uint32_t default_ink_ = 0x000000u;
    PointMarker point_marker_ = PointMarker::kDot;

    int clip_depth_ = 0;

    int clip_count_ = 0;

};

}
