#include "dwg/rendering/pixel_buffer.hpp"

#include <algorithm>
#include <cmath>

namespace dwg::rendering {
namespace {

constexpr double kTwoPi = 6.283185307179586476925286766559;
constexpr double kDiag = 0.7071067811865476;

double ClampCoord(double v) noexcept {
    if (std::isnan(v) || std::isinf(v)) return 0.0;
    return std::clamp(v, -1e9, 1e9);
}

double DistanceToSegment(double px, double py, double ax, double ay, double bx,
                         double by) noexcept {
    const double dx = bx - ax, dy = by - ay;
    const double len2 = dx * dx + dy * dy;
    double t = len2 > 0.0 ? ((px - ax) * dx + (py - ay) * dy) / len2 : 0.0;
    t = std::clamp(t, 0.0, 1.0);
    const double ex = ax + t * dx - px, ey = ay + t * dy - py;
    return std::sqrt(ex * ex + ey * ey);
}

double PixelCoverage(int px, int py, double ax, double ay, double bx, double by,
                     double half) noexcept {
    const double d = DistanceToSegment(static_cast<double>(px), static_cast<double>(py),
                                       ax, ay, bx, by);
    if (d <= half - kDiag) return 1.0;
    if (d >= half + kDiag) return 0.0;
    int hit = 0;
    for (int sy = 0; sy < 4; ++sy) {
        const double qy = static_cast<double>(py) - 0.5 + (static_cast<double>(sy) + 0.5) / 4.0;
        for (int sx = 0; sx < 4; ++sx) {
            const double qx = static_cast<double>(px) - 0.5 + (static_cast<double>(sx) + 0.5) / 4.0;
            if (DistanceToSegment(qx, qy, ax, ay, bx, by) <= half) ++hit;
        }
    }
    return static_cast<double>(hit) / 16.0;
}

int StepsFor(double arc_length) noexcept {
    const double raw = std::ceil(arc_length / 0.25);
    const int n = raw > 4096.0 ? 4096 : static_cast<int>(raw);
    return std::clamp(n, 12, 4096);
}

}

PixelBuffer::PixelBuffer(int width, int height)
    : width_(width > 0 ? width : 1), height_(height > 0 ? height : 1) {
    pixels_.assign(static_cast<std::size_t>(width_) * height_ * 4u, 0u);
    Clear(255, 255, 255);
}

void PixelBuffer::Clear(std::uint8_t r, std::uint8_t g, std::uint8_t b) {
    for (std::size_t i = 0; i < pixels_.size(); i += 4) {
        pixels_[i] = b;
        pixels_[i + 1] = g;
        pixels_[i + 2] = r;
        pixels_[i + 3] = 255;
    }
}

void PixelBuffer::SetPixel(int x, int y, std::uint8_t r, std::uint8_t g, std::uint8_t b) {
    if (x < 0 || x >= width_ || y < 0 || y >= height_) return;
    const std::size_t idx = (static_cast<std::size_t>(y) * width_ + x) * 4u;
    pixels_[idx] = b;
    pixels_[idx + 1] = g;
    pixels_[idx + 2] = r;
    pixels_[idx + 3] = 255;
}

void PixelBuffer::BlendPixel(int x, int y, std::uint8_t r, std::uint8_t g, std::uint8_t b,
                             double coverage) {
    if (x < 0 || x >= width_ || y < 0 || y >= height_) return;
    if (coverage <= 0.0) return;
    if (coverage > 1.0) coverage = 1.0;
    const std::size_t idx = (static_cast<std::size_t>(y) * width_ + x) * 4u;
    const double inv = 1.0 - coverage;
    const auto mix = [coverage, inv](std::uint8_t ink, std::uint8_t paper) {
        const double v = std::round(ink * coverage + paper * inv);
        return static_cast<std::uint8_t>(v > 255.0 ? 255 : (v < 0.0 ? 0 : v));
    };
    pixels_[idx] = mix(b, pixels_[idx]);
    pixels_[idx + 1] = mix(g, pixels_[idx + 1]);
    pixels_[idx + 2] = mix(r, pixels_[idx + 2]);
    pixels_[idx + 3] = 255;
}

void PixelBuffer::Stroke(double ax, double ay, double bx, double by, double w,
                         std::uint8_t r, std::uint8_t g, std::uint8_t b) {
    const double half = w / 2.0;
    const double pad = half + 1.0;
    int x0 = static_cast<int>(std::floor(std::min(ax, bx) - pad));
    int x1 = static_cast<int>(std::ceil(std::max(ax, bx) + pad));
    int y0 = static_cast<int>(std::floor(std::min(ay, by) - pad));
    int y1 = static_cast<int>(std::ceil(std::max(ay, by) + pad));
    if (x1 < 0 || y1 < 0 || x0 > width_ || y0 > height_) return;
    x0 = std::max(0, x0);
    y0 = std::max(0, y0);
    x1 = std::min(width_ - 1, x1);
    y1 = std::min(height_ - 1, y1);

    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            const double c = PixelCoverage(x, y, ax, ay, bx, by, half);
            if (c > 0.0) BlendPixel(x, y, r, g, b, c);
        }
    }
}

void PixelBuffer::DrawLine(double x0, double y0, double x1, double y1,
                           std::uint8_t r, std::uint8_t g, std::uint8_t b, double thickness) {
    const double w = std::max(1.0, thickness);
    Stroke(ClampCoord(x0), ClampCoord(y0), ClampCoord(x1), ClampCoord(y1), w, r, g, b);
}

void PixelBuffer::DrawCircle(double cx, double cy, double radius,
                             std::uint8_t r, std::uint8_t g, std::uint8_t b, double thickness) {
    if (radius <= 0.0) {
        SetPixel(static_cast<int>(std::lround(cx)), static_cast<int>(std::lround(cy)), r, g, b);
        return;
    }
    const double w = std::max(1.0, thickness);
    const int steps = StepsFor(radius * kTwoPi);
    const double da = kTwoPi / steps;
    double px = cx + radius, py = cy;
    for (int i = 1; i <= steps; ++i) {
        const double a = da * i;
        const double nx = cx + radius * std::cos(a);
        const double ny = cy + radius * std::sin(a);
        Stroke(px, py, nx, ny, w, r, g, b);
        px = nx;
        py = ny;
    }
}

void PixelBuffer::DrawArc(double cx, double cy, double radius, double start_angle,
                          double end_angle, std::uint8_t r, std::uint8_t g, std::uint8_t b,
                          double thickness) {
    if (radius <= 0.0) {
        SetPixel(static_cast<int>(std::lround(cx)), static_cast<int>(std::lround(cy)), r, g, b);
        return;
    }
    double a1 = end_angle;
    if (a1 < start_angle) a1 += kTwoPi;
    const double w = std::max(1.0, thickness);
    const int steps = StepsFor(radius * std::abs(a1 - start_angle));
    const double da = (a1 - start_angle) / steps;

    double px = cx + radius * std::cos(start_angle);
    double py = cy - radius * std::sin(start_angle);
    for (int i = 1; i <= steps; ++i) {
        const double a = start_angle + da * i;
        const double nx = cx + radius * std::cos(a);
        const double ny = cy - radius * std::sin(a);
        Stroke(px, py, nx, ny, w, r, g, b);
        px = nx;
        py = ny;
    }
}

void PixelBuffer::FillCircle(double cx, double cy, double radius,
                             std::uint8_t r, std::uint8_t g, std::uint8_t b) {
    if (radius < 0.0) return;
    if (radius == 0.0) {
        SetPixel(static_cast<int>(std::lround(cx)), static_cast<int>(std::lround(cy)), r, g, b);
        return;
    }

    const double y0 = std::max(0.0, cy - radius);
    const double y1 = std::min(static_cast<double>(height_ - 1), cy + radius);
    const double x0 = std::max(0.0, cx - radius);
    const double x1 = std::min(static_cast<double>(width_ - 1), cx + radius);
    const long iy0 = static_cast<long>(std::ceil(y0));
    const long iy1 = static_cast<long>(std::floor(y1));
    const long ix0 = static_cast<long>(std::ceil(x0));
    const long ix1 = static_cast<long>(std::floor(x1));
    if (iy0 > iy1 || ix0 > ix1) return;
    const double r2 = radius * radius;
    for (long y = iy0; y <= iy1; ++y) {
        const double dy = static_cast<double>(y) - cy;
        const double inner = r2 - dy * dy;
        if (inner < 0.0) continue;
        const double half = std::sqrt(inner);
        const long xa = std::max(ix0, static_cast<long>(std::ceil(cx - half)));
        const long xb = std::min(ix1, static_cast<long>(std::floor(cx + half)));
        for (long x = xa; x <= xb; ++x)
            SetPixel(static_cast<int>(x), static_cast<int>(y), r, g, b);
    }
}

void PixelBuffer::FillPolygon(const std::vector<double>& xy,
                              std::uint8_t r, std::uint8_t g, std::uint8_t b,
                              std::uint8_t alpha) {
    const std::size_t n = xy.size() / 2;
    if (n < 3) return;
    double min_y = xy[1], max_y = xy[1];
    for (std::size_t i = 1; i < n; ++i) {
        min_y = std::min(min_y, xy[i * 2 + 1]);
        max_y = std::max(max_y, xy[i * 2 + 1]);
    }
    const int iy0 = std::max(0, static_cast<int>(std::floor(min_y)));
    const int iy1 = std::min(height_ - 1, static_cast<int>(std::ceil(max_y)));
    if (iy0 > iy1) return;

    const double a = alpha / 255.0;
    for (int y = iy0; y <= iy1; ++y) {
        std::vector<double> xs;
        for (std::size_t i = 0, j = n - 1; i < n; j = i++) {
            const double yi = xy[i * 2 + 1], yj = xy[j * 2 + 1];
            if ((yi <= static_cast<double>(y) && yj > static_cast<double>(y)) ||
                (yj <= static_cast<double>(y) && yi > static_cast<double>(y))) {
                const double t = (static_cast<double>(y) - yi) / (yj - yi);
                xs.push_back(xy[i * 2] + t * (xy[j * 2] - xy[i * 2]));
            }
        }
        std::sort(xs.begin(), xs.end());
        for (std::size_t k = 0; k + 1 < xs.size(); k += 2) {
            const int x0 = std::max(0, static_cast<int>(std::floor(xs[k])));
            const int x1 = std::min(width_ - 1, static_cast<int>(std::ceil(xs[k + 1])));
            for (int x = x0; x <= x1; ++x) {
                if (alpha == 255) {
                    SetPixel(x, y, r, g, b);
                } else {

                    const std::size_t idx = (static_cast<std::size_t>(y) * width_ + x) * 4u;
                    const double inv = 1.0 - a;
                    pixels_[idx] = static_cast<std::uint8_t>(b * a + pixels_[idx] * inv);
                    pixels_[idx + 1] = static_cast<std::uint8_t>(g * a + pixels_[idx + 1] * inv);
                    pixels_[idx + 2] = static_cast<std::uint8_t>(r * a + pixels_[idx + 2] * inv);
                    pixels_[idx + 3] = 255;
                }
            }
        }
    }
}

}
