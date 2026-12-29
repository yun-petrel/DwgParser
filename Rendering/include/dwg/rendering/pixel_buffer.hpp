#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace dwg::rendering {

class PixelBuffer {
public:
    PixelBuffer(int width, int height);

    [[nodiscard]] int Width() const noexcept { return width_; }
    [[nodiscard]] int Height() const noexcept { return height_; }

    [[nodiscard]] const std::vector<std::uint8_t>& Pixels() const noexcept { return pixels_; }

    void Clear(std::uint8_t r, std::uint8_t g, std::uint8_t b);

    void SetPixel(int x, int y, std::uint8_t r, std::uint8_t g, std::uint8_t b);

    void BlendPixel(int x, int y, std::uint8_t r, std::uint8_t g, std::uint8_t b,
                    double coverage);

    void DrawLine(double x0, double y0, double x1, double y1,
                  std::uint8_t r, std::uint8_t g, std::uint8_t b, double thickness);

    void DrawCircle(double cx, double cy, double radius,
                    std::uint8_t r, std::uint8_t g, std::uint8_t b, double thickness);

    void DrawArc(double cx, double cy, double radius, double start_angle, double end_angle,
                 std::uint8_t r, std::uint8_t g, std::uint8_t b, double thickness);

    void FillCircle(double cx, double cy, double radius,
                    std::uint8_t r, std::uint8_t g, std::uint8_t b);

    void FillPolygon(const std::vector<double>& xy,
                     std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t alpha);

private:

    void Stroke(double ax, double ay, double bx, double by, double w,
                std::uint8_t r, std::uint8_t g, std::uint8_t b);

    int width_ = 0;
    int height_ = 0;
    std::vector<std::uint8_t> pixels_;
};

}
