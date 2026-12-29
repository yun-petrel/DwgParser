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
