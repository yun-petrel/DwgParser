#include "dwg/rendering/raster_device.hpp"

#include "dwg/rendering/arc_sweep.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "dwg/rendering/dash_sampler.hpp"
#include "dwg/rendering/aci_palette.hpp"
#include "dwg/rendering/mtext_layout.hpp"
#include "dwg/rendering/mtext_wrap.hpp"
#include "dwg/rendering/shx_text_shapes.hpp"
#include "dwg/rendering/style_ttf_fonts.hpp"
#include "dwg/rendering/text_layout.hpp"
#include "dwg/rendering/lineweight.hpp"
#include "mtext_run_style.hpp"
#include "text_ink_span.hpp"

namespace dwg::rendering {
namespace {

using detail::AddGlyphInk;
using detail::AddInkX;
using detail::InkAlignCursor;
using detail::InkSpan;
using detail::MakeTtfFallbackBackend;
using detail::MeasureInkSpan;

constexpr double kTwoPi = 6.283185307179586476925286766559;
constexpr double kPi = 3.141592653589793238462643383279;

constexpr std::uint32_t kDefaultInk = 0x000000u;

constexpr std::uint8_t kPaper = 255;

std::uint8_t ChannelOf(std::uint32_t color, int shift) noexcept {
    return static_cast<std::uint8_t>((color >> shift) & 0xFFu);
}

bool TextHasCjk(std::string_view text) {
    for (std::size_t i = 0; i < text.size();) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        char32_t cp = c;
        std::size_t n = 1;
        if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; n = 2; }
        else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; n = 3; }
        else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; n = 4; }
        for (std::size_t k = 1; k < n && i + k < text.size(); ++k)
            cp = (cp << 6) | (static_cast<unsigned char>(text[i + k]) & 0x3F);
        if (cp >= 0x2E80) return true;
        i += n;
    }
    return false;
}

double DistToSegment(double px, double py, const double ax, const double ay, const double bx,
                     const double by) noexcept {
    const double dx = bx - ax;
    const double dy = by - ay;
    const double len2 = dx * dx + dy * dy;
    if (len2 <= 0.0) return std::hypot(px - ax, py - ay);
    double t = ((px - ax) * dx + (py - ay) * dy) / len2;
    t = std::clamp(t, 0.0, 1.0);
    return std::hypot(px - (ax + t * dx), py - (ay + t * dy));
}

inline int ClampSteps(double raw, int lo) noexcept {
    if (!std::isfinite(raw) || raw >= 4096.0) return 4096;
    return std::max(lo, static_cast<int>(raw));
}

inline int SnapHairline(double center, int extent) noexcept {
    int i = static_cast<int>(std::lround(center - 0.5));
    if (center >= 0.0 && center <= static_cast<double>(extent))
        i = std::clamp(i, 0, extent - 1);
    return i;
}

}

RasterDevice::RasterDevice(int width, int height)
    : width_(std::max(width, 1)), height_(std::max(height, 1)) {
    rgb_.assign(static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_) * 3u, kPaper);
    clip_ = ClipRect{0, 0, width_ - 1, height_ - 1};
}

void RasterDevice::SetDarkBackground(bool dark) noexcept {
    dark_ = dark;

    if (dark) {
        paper_rgb_ = 0x1E1E1Eu;
        default_ink_ = 0xFFFFFFu;
    } else {
        paper_rgb_ = 0xFFFFFFu;
        default_ink_ = 0x000000u;
    }
    std::fill(rgb_.begin(), rgb_.end(), paper_rgb_);
    ink_pixels_ = 0;
}

void RasterDevice::SetLineweightDisplay(bool on) noexcept { lineweight_display_ = on; }

void RasterDevice::ClearCanvas() noexcept {
    std::fill(rgb_.begin(), rgb_.end(), paper_rgb_);
    ink_pixels_ = 0;
    element_count_ = 0;
}

RasterDevice::Pt RasterDevice::ToOutput(const dwg::core::Vec2& world) const noexcept {
    const auto p = transform_.Apply(world);
    return Pt{p.x, p.y};
}

void RasterDevice::BeginPass(const Viewport& viewport) {
    viewport_ = viewport;
    transform_ = ViewTransform::From(viewport);
    ClearCanvas();
    clip_stack_.clear();
    clip_ = ClipRect{0, 0, width_ - 1, height_ - 1};
    ++pass_count_;
    pass_open_ = true;
}

void RasterDevice::EndPass() {
    clip_stack_.clear();
    clip_ = ClipRect{0, 0, width_ - 1, height_ - 1};
    pass_open_ = false;
}

void RasterDevice::PushClipRect(const dwg::core::Vec2& corner_a,
                                const dwg::core::Vec2& corner_b) {
    const auto pa = ToOutput(corner_a);
    const auto pb = ToOutput(corner_b);
    const double min_px = std::min(pa.x, pb.x);
    const double max_px = std::max(pa.x, pb.x);
    const double min_py = std::min(pa.y, pb.y);
    const double max_py = std::max(pa.y, pb.y);

    ClipRect next;
    next.min_x = std::max(clip_.min_x, static_cast<int>(std::floor(min_px)) - 1);
    next.min_y = std::max(clip_.min_y, static_cast<int>(std::floor(min_py)) - 1);
    next.max_x = std::min(clip_.max_x, static_cast<int>(std::ceil(max_px)) + 1);
    next.max_y = std::min(clip_.max_y, static_cast<int>(std::ceil(max_py)) + 1);
    clip_stack_.push_back(clip_);
    clip_ = next;
}

void RasterDevice::PopClip() {
    if (!clip_stack_.empty()) {
        clip_ = clip_stack_.back();
        clip_stack_.pop_back();
    }
}

double RasterDevice::HalfWidth(double world_width) const noexcept {
    const double w = transform_.ApplyLength(world_width);

    return w > 0.0 ? std::max(w * 0.5, 0.5) : 0.5;
}

double RasterDevice::StrokeHalfWidth(const StrokeStyle& stroke) const noexcept {

    if (!lineweight_display_) return 0.25;
    if (stroke.width_px > 0) {

        const double mm = (static_cast<double>(stroke.width_px) - 1.0) /
                           dwg::rendering::Lineweight::kDefaultPixelsPerMillimetre;
        const double px_per_mm = transform_.ApplyLength(1.0);
        if (px_per_mm > 0.0 && std::isfinite(px_per_mm))
            return std::max((1.0 + mm * px_per_mm) * 0.5, 0.5);
        return static_cast<double>(stroke.width_px) * 0.5;
    }
    return HalfWidth(stroke.width);
}

void RasterDevice::DashToPixels(const StrokeStyle& stroke, std::vector<double>& out) const {
    out.clear();

    bool any_ink = false;
    for (const double d : stroke.dash_pattern) {
        if (d > 0.0) {
            any_ink = true;
            break;
        }
    }
    if (!any_ink) return;
    out.reserve(stroke.dash_pattern.size());
    for (const double d : stroke.dash_pattern) {

        out.push_back(transform_.ApplyLength(d));
    }
}

void RasterDevice::Blend(int x, int y, std::uint32_t color, double coverage) noexcept {
    if (x < 0 || y < 0 || x >= width_ || y >= height_) return;
    if (x < clip_.min_x || x > clip_.max_x || y < clip_.min_y || y > clip_.max_y) return;
    if (coverage <= 0.0) return;
    if (coverage > 1.0) coverage = 1.0;
    const std::size_t i =
        (static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(x)) * 3u;
    const double keep = 1.0 - coverage;
    rgb_[i + 0] = static_cast<std::uint8_t>(
        std::lround(static_cast<double>(rgb_[i + 0]) * keep + ChannelOf(color, 16) * coverage));
    rgb_[i + 1] = static_cast<std::uint8_t>(
        std::lround(static_cast<double>(rgb_[i + 1]) * keep + ChannelOf(color, 8) * coverage));
    rgb_[i + 2] = static_cast<std::uint8_t>(
        std::lround(static_cast<double>(rgb_[i + 2]) * keep + ChannelOf(color, 0) * coverage));
    if (coverage >= 0.5) ++ink_pixels_;
}

void RasterDevice::StrokeSegment(const Pt& a, const Pt& b, std::uint32_t color, double half_width,
                                 const std::vector<double>* dash, std::size_t* dash_idx,
                                 double* dash_phase) {
    if (dash == nullptr || dash->empty()) {

        if (half_width <= 0.5) {
            const double dx = b.x - a.x;
            const double dy = b.y - a.y;
            if (std::fabs(dx) < 1e-12 && std::fabs(dy) < 1e-12) {
                Blend(static_cast<int>(std::floor(a.x)), static_cast<int>(std::floor(a.y)),
                      color, 1.0);
                return;
            }
            if (std::fabs(dx) >= std::fabs(dy)) {

                const double slope = dy / dx;
                const int i0 = static_cast<int>(std::floor(std::min(a.x, b.x)));
                int i1 = static_cast<int>(std::ceil(std::max(a.x, b.x))) - 1;
                if (i1 < i0) i1 = i0;
                for (int x = i0; x <= i1; ++x) {
                    const double yc = a.y + (x + 0.5 - a.x) * slope;
                    Blend(x, SnapHairline(yc, height_), color, 1.0);
                }
            } else {

                const double slope = dx / dy;
                const int j0 = static_cast<int>(std::floor(std::min(a.y, b.y)));
                int j1 = static_cast<int>(std::ceil(std::max(a.y, b.y))) - 1;
                if (j1 < j0) j1 = j0;
                for (int y = j0; y <= j1; ++y) {
                    const double xc = a.x + (y + 0.5 - a.y) * slope;
                    Blend(SnapHairline(xc, width_), y, color, 1.0);
                }
            }
            return;
        }
        const double lo_x = std::min(a.x, b.x) - half_width - 1.0;
        const double hi_x = std::max(a.x, b.x) + half_width + 1.0;
        const double lo_y = std::min(a.y, b.y) - half_width - 1.0;
        const double hi_y = std::max(a.y, b.y) + half_width + 1.0;
        const int x0 = std::max(0, static_cast<int>(std::floor(lo_x)));
        const int x1 = std::min(width_ - 1, static_cast<int>(std::ceil(hi_x)));
        const int y0 = std::max(0, static_cast<int>(std::floor(lo_y)));
        const int y1 = std::min(height_ - 1, static_cast<int>(std::ceil(hi_y)));
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                const double d = DistToSegment(x + 0.5, y + 0.5, a.x, a.y, b.x, b.y);

                const double cov = std::clamp(half_width + 0.5 - d, 0.0, 1.0);
                Blend(x, y, color, cov);
            }
        }
        return;
    }

    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double len = std::hypot(dx, dy);
    if (len <= 0.0) return;
    const std::size_t n = dash->size();
    std::size_t idx = dash_idx != nullptr ? *dash_idx % n : 0u;
    double phase = dash_phase != nullptr ? *dash_phase : 0.0;
    double pos = 0.0;
    int guard = 0;
    while (pos < len && guard++ < 100000) {
        const double cur = (*dash)[idx];
        const double cur_len = std::abs(cur);
        if (cur_len <= 1e-12) {
            idx = (idx + 1u) % n;
            phase = 0.0;
            continue;
        }
        const double seg_end = std::min(len, pos + (cur_len - phase));
        if (cur > 0.0) {
            const double t0 = pos / len;
            const double t1 = seg_end / len;
            StrokeSegment(Pt{a.x + dx * t0, a.y + dy * t0},
                          Pt{a.x + dx * t1, a.y + dy * t1}, color, half_width, nullptr);
        }
        phase += seg_end - pos;
        pos = seg_end;
        if (phase >= cur_len - 1e-9) {
            phase = 0.0;
            idx = (idx + 1u) % n;
        }
    }
    if (dash_idx != nullptr) *dash_idx = idx;
    if (dash_phase != nullptr) *dash_phase = phase;
}

void RasterDevice::StrokePolyline(const std::vector<Pt>& pts, bool closed, std::uint32_t color,
                                  double half_width, const std::vector<double>* dash) {
    if (pts.size() < 2) {
        if (pts.size() == 1) {

            const auto& p = pts.front();
            const int x = static_cast<int>(std::floor(p.x));
            const int y = static_cast<int>(std::floor(p.y));
            Blend(x, y, color, 1.0);
        }
        return;
    }

    std::size_t dash_idx = 0;
    double dash_phase = 0.0;
    if (dash != nullptr && !dash->empty()) {
        double total = 0.0;
        for (std::size_t i = 1; i < pts.size(); ++i)
            total += std::hypot(pts[i].x - pts[i - 1].x, pts[i].y - pts[i - 1].y);
        if (closed) total += std::hypot(pts.front().x - pts.back().x,
                                        pts.front().y - pts.back().y);
        DashSampler::Advance(*dash, DashSampler::CenteredPhase(*dash, total), dash_idx,
                             dash_phase);
    }
    for (std::size_t i = 1; i < pts.size(); ++i) {
        StrokeSegment(pts[i - 1], pts[i], color, half_width, dash, &dash_idx, &dash_phase);
    }
    if (closed) StrokeSegment(pts.back(), pts.front(), color, half_width, dash, &dash_idx,
                              &dash_phase);

}

void RasterDevice::FillRing(const std::vector<Pt>& ring, std::uint32_t color,
                            const FillStyle* gradient, double opacity) {
    const std::vector<Pt>* single[1] = {&ring};
    FillRings(single, color, gradient, opacity);
}

void RasterDevice::FillRings(std::span<const std::vector<Pt>* const> rings, std::uint32_t color,
                             const FillStyle* gradient, double opacity) {

    double lo_y = std::numeric_limits<double>::infinity();
    double hi_y = -std::numeric_limits<double>::infinity();
    for (const auto* ring : rings) {
        if (ring->size() < 3) continue;
        for (const auto& p : *ring) {
            lo_y = std::min(lo_y, p.y);
            hi_y = std::max(hi_y, p.y);
        }
    }
    if (!(lo_y <= hi_y)) return;

    double gx = 1.0, gy = 0.0, gcx = 0.0, gcy = 0.0, ginv = 0.0;
    std::uint32_t c0 = 0, c1 = 0;
    double p0 = 0.0, p1 = 1.0;
    if (gradient != nullptr && gradient->stop_count == 2) {
        const double rad = gradient->gradient_angle * 3.14159265358979323846 / 180.0;
        gx = std::cos(rad);
        gy = -std::sin(rad);
        double lo_x = std::numeric_limits<double>::infinity();
        double hi_x = -std::numeric_limits<double>::infinity();
        for (const auto* ring : rings) {
            for (const auto& p : *ring) {
                lo_x = std::min(lo_x, p.x);
                hi_x = std::max(hi_x, p.x);
            }
        }
        gcx = (lo_x + hi_x) / 2.0;
        gcy = (lo_y + hi_y) / 2.0;
        const double axis = std::abs((hi_x - lo_x) * gx) + std::abs((hi_y - lo_y) * gy);
        ginv = axis > 1e-9 ? 1.0 / axis : 0.0;
        c0 = gradient->stops[0].color & 0xFFFFFFu;
        c1 = gradient->stops[1].color & 0xFFFFFFu;
        p0 = gradient->stops[0].shift;
        p1 = gradient->stops[1].shift;
    }
    const int y0 = std::max(0, static_cast<int>(std::floor(lo_y)));
    const int y1 = std::min(height_ - 1, static_cast<int>(std::ceil(hi_y)));
    std::vector<double> xs;
    for (int y = y0; y <= y1; ++y) {
        const double sy = y + 0.5;
        xs.clear();
        for (const auto* ring : rings) {
            if (ring->size() < 3) continue;
            const auto& r = *ring;
            for (std::size_t i = 0; i < r.size(); ++i) {
                const auto& a = r[i];
                const auto& b = r[(i + 1u) % r.size()];

                if ((a.y <= sy && b.y > sy) || (b.y <= sy && a.y > sy)) {
                    const double t = (sy - a.y) / (b.y - a.y);
                    xs.push_back(a.x + t * (b.x - a.x));
                }
            }
        }
        if (xs.size() < 2) continue;
        std::sort(xs.begin(), xs.end());
        for (std::size_t k = 0; k + 1 < xs.size(); k += 2) {
            const int xa = static_cast<int>(std::ceil(xs[k] - 0.5));
            const int xb = static_cast<int>(std::floor(xs[k + 1] - 0.5));
            for (int x = std::max(0, xa); x <= std::min(width_ - 1, xb); ++x) {
                if (gradient == nullptr || gradient->stop_count != 2) {
                    Blend(x, y, color, opacity);
                    continue;
                }

                double t = ((x + 0.5 - gcx) * gx + (y + 0.5 - gcy) * gy) * ginv + 0.5;
                double u = p1 > p0 + 1e-9 ? (t - p0) / (p1 - p0) : t;
                u = std::min(1.0, std::max(0.0, u));
                const std::uint32_t mix =
                    (static_cast<std::uint32_t>(std::lround(
                         static_cast<double>((c0 >> 16) & 0xFFu) +
                         static_cast<double>((c1 >> 16) & 0xFFu) * u -
                         static_cast<double>((c0 >> 16) & 0xFFu) * u))
                     << 16) |
                    (static_cast<std::uint32_t>(std::lround(
                         static_cast<double>((c0 >> 8) & 0xFFu) +
                         static_cast<double>((c1 >> 8) & 0xFFu) * u -
                         static_cast<double>((c0 >> 8) & 0xFFu) * u))
                     << 8) |
                    static_cast<std::uint32_t>(std::lround(
                        static_cast<double>(c0 & 0xFFu) + static_cast<double>(c1 & 0xFFu) * u -
                        static_cast<double>(c0 & 0xFFu) * u));
                Blend(x, y, mix, opacity);
            }
        }
    }
}

void RasterDevice::FillRingsAA(std::span<const std::vector<Pt>* const> rings,
                               std::uint32_t color) {

    double lo_y = std::numeric_limits<double>::infinity();
    double hi_y = -std::numeric_limits<double>::infinity();
    for (const auto* ring : rings) {
        if (ring->size() < 3) continue;
        for (const auto& p : *ring) {
            lo_y = std::min(lo_y, p.y);
            hi_y = std::max(hi_y, p.y);
        }
    }
    if (!(lo_y <= hi_y)) return;

    const int y0 = std::max(clip_.min_y, static_cast<int>(std::floor(lo_y)));
    const int y1 = std::min(clip_.max_y, static_cast<int>(std::ceil(hi_y)));
    const int x_lo = std::max(clip_.min_x, 0);
    const int x_hi = std::min(clip_.max_x, width_ - 1);
    if (x_lo > x_hi) return;

    std::vector<double> coverage(static_cast<std::size_t>(width_), 0.0);
    struct Crossing {
        double x;
        int dir;
    };
    std::vector<Crossing> xs;
    for (int y = y0; y <= y1; ++y) {
        std::fill(coverage.begin() + x_lo, coverage.begin() + x_hi + 1, 0.0);
        for (int j = 0; j < 4; ++j) {
            const double sy = y + (static_cast<double>(j) + 0.5) * 0.25;
            xs.clear();
            for (const auto* ring : rings) {
                if (ring->size() < 3) continue;
                const auto& r = *ring;
                for (std::size_t i = 0; i < r.size(); ++i) {
                    const auto& a = r[i];
                    const auto& b = r[(i + 1u) % r.size()];
                    if ((a.y <= sy && b.y > sy) || (b.y <= sy && a.y > sy)) {
                        const double t = (sy - a.y) / (b.y - a.y);
                        xs.push_back({a.x + t * (b.x - a.x), b.y > a.y ? 1 : -1});
                    }
                }
            }
            if (xs.size() < 2) continue;
            std::sort(xs.begin(), xs.end(),
                      [](const Crossing& a, const Crossing& b) { return a.x < b.x; });

            int winding = 0;
            double span_start = 0.0;
            for (const auto& c : xs) {
                const int prev = winding;
                winding += c.dir;
                if (prev == 0 && winding != 0) {
                    span_start = c.x;
                } else if (prev != 0 && winding == 0) {
                    const double a = span_start;
                    const double b = c.x;
                    if (!(b > a)) continue;
                    const int ix0 = std::max(x_lo, static_cast<int>(std::floor(a)));
                    const int ix1 = std::min(x_hi, static_cast<int>(std::ceil(b)) - 1);
                    for (int x = ix0; x <= ix1; ++x) {
                        const double l = std::max(a, static_cast<double>(x));
                        const double r = std::min(b, static_cast<double>(x + 1));
                        if (r > l) coverage[static_cast<std::size_t>(x)] += (r - l) * 0.25;
                    }
                }
            }
        }
        for (int x = x_lo; x <= x_hi; ++x) {
            const double cov = std::min(1.0, coverage[static_cast<std::size_t>(x)]);
            if (cov > 1e-6) Blend(x, y, color, cov);
        }
    }
}

void RasterDevice::DrawLine(const dwg::core::Vec2& a, const dwg::core::Vec2& b,
                            const StrokeStyle& stroke) {
    const std::uint32_t color =
        (stroke.by_layer || stroke.color == 0) ? default_ink_ : (stroke.color & 0xFFFFFFu);
    std::vector<double> dash;
    DashToPixels(stroke, dash);
    const auto pa = ToOutput(a);
    const auto pb = ToOutput(b);
    StrokePolyline(std::vector<Pt>{pa, pb}, false, color, StrokeHalfWidth(stroke),
                   dash.empty() ? nullptr : &dash);
    ++element_count_;
}

void RasterDevice::DrawRect(const dwg::core::Vec2& corner_a, const dwg::core::Vec2& corner_b,
                            const StrokeStyle& stroke) {
    const std::uint32_t color =
        (stroke.by_layer || stroke.color == 0) ? default_ink_ : (stroke.color & 0xFFFFFFu);
    std::vector<double> dash;
    DashToPixels(stroke, dash);
    const auto pts = std::vector<Pt>{ToOutput(corner_a), ToOutput(dwg::core::Vec2{corner_b.x, corner_a.y}),
                                     ToOutput(corner_b), ToOutput(dwg::core::Vec2{corner_a.x, corner_b.y})};
    StrokePolyline(pts, true, color, StrokeHalfWidth(stroke), dash.empty() ? nullptr : &dash);
    ++element_count_;
}

void RasterDevice::DrawArc(const dwg::core::Vec2& center, double radius, double start_angle,
                           double end_angle, const StrokeStyle& stroke) {

    if (radius <= 0.0) {
        ++element_count_;
        return;
    }
    const std::uint32_t color =
        (stroke.by_layer || stroke.color == 0) ? default_ink_ : (stroke.color & 0xFFFFFFu);
    std::vector<double> dash;
    DashToPixels(stroke, dash);

    const double sweep = SweepBetween(start_angle, end_angle);

    const double r_out = transform_.ApplyLength(radius);
    const int steps = ClampSteps(std::ceil(sweep * r_out / 2.0), 8);
    std::vector<Pt> pts;
    pts.reserve(static_cast<std::size_t>(steps) + 2u);
    for (int i = 0; i <= steps; ++i) {
        const double ang = start_angle + sweep * static_cast<double>(i) / static_cast<double>(steps);
        pts.push_back(ToOutput(dwg::core::Vec2{center.x + radius * std::cos(ang),
                                               center.y + radius * std::sin(ang)}));
    }
    StrokePolyline(pts, false, color, StrokeHalfWidth(stroke), dash.empty() ? nullptr : &dash);
    ++element_count_;
}

void RasterDevice::DrawCircle(const dwg::core::Vec2& center, double radius,
                              const StrokeStyle& stroke, const FillStyle& fill) {
    if (radius <= 0.0) return;
    const std::uint32_t stroke_color =
        (stroke.by_layer || stroke.color == 0) ? default_ink_ : (stroke.color & 0xFFFFFFu);
    if (!fill.none) {
        std::vector<Pt> ring;
        const double r_out = transform_.ApplyLength(radius);
        const int steps = ClampSteps(std::ceil(kTwoPi * r_out / 2.0), 16);
        ring.reserve(static_cast<std::size_t>(steps));
        for (int i = 0; i < steps; ++i) {
            const double ang = kTwoPi * static_cast<double>(i) / static_cast<double>(steps);
            ring.push_back(ToOutput(dwg::core::Vec2{center.x + radius * std::cos(ang),
                                                    center.y + radius * std::sin(ang)}));
        }
        const std::uint32_t fill_color =
            fill.color == 0 ? stroke_color : (fill.color & 0xFFFFFFu);
        FillRing(ring, fill_color, nullptr, fill.opacity);
        if (fill.stroked) StrokePolyline(ring, true, stroke_color, StrokeHalfWidth(stroke), nullptr);
        ++element_count_;
        return;
    }
    DrawArc(center, radius, 0.0, kTwoPi, stroke);
}

void RasterDevice::SetPointMarker(PointMarker marker) noexcept { point_marker_ = marker; }

void RasterDevice::DrawPointMarker(const dwg::core::Vec2& center, const StrokeStyle& stroke,
                                   const FillStyle& fill, double radius_world) {
    const auto c = ToOutput(center);
    const std::uint32_t color = (stroke.by_layer || stroke.color == 0)
                                    ? default_ink_
                                    : (stroke.color & 0xFFFFFFu);
    if (radius_world > 0.0) {
        const double arm = std::max(transform_.ApplyLength(radius_world), 0.5);
        auto seg = [&](double x1, double y1, double x2, double y2) {
            StrokeSegment(Pt{x1, y1}, Pt{x2, y2}, color, 0.5, nullptr);
        };
        auto dot = [&]() {
            Blend(static_cast<int>(std::floor(c.x)), static_cast<int>(std::floor(c.y)), color,
                  1.0);
        };
        auto ring = [&]() {
            std::vector<Pt> pts;
            const int steps =
                std::clamp(static_cast<int>(std::ceil(kTwoPi * arm / 2.0)), 24, 512);
            pts.reserve(static_cast<std::size_t>(steps));
            for (int i = 0; i < steps; ++i) {
                const double ang = kTwoPi * static_cast<double>(i) / static_cast<double>(steps);
                pts.push_back(Pt{c.x + arm * std::cos(ang), c.y + arm * std::sin(ang)});
            }
            StrokePolyline(pts, true, color, 0.5, nullptr);
        };
        auto square = [&]() {
            const std::vector<Pt> pts{Pt{c.x - arm, c.y - arm}, Pt{c.x + arm, c.y - arm},
                                      Pt{c.x + arm, c.y + arm}, Pt{c.x - arm, c.y + arm}};
            StrokePolyline(pts, true, color, 0.5, nullptr);
        };
        auto plus = [&]() {
            const double h = 2.0 * arm;
            seg(c.x - h, c.y, c.x + h, c.y);
            seg(c.x, c.y - h, c.x, c.y + h);
        };
        auto xcross = [&]() {
            const double d = arm * 1.4142135623730951;
            seg(c.x - d, c.y - d, c.x + d, c.y + d);
            seg(c.x - d, c.y + d, c.x + d, c.y - d);
        };
        auto bar = [&]() {
            const double h = 0.5 * arm;
            seg(c.x, c.y - h, c.x, c.y + h);
        };
        if (PointMarkerHasCircle(point_marker_)) ring();
        if (PointMarkerHasSquare(point_marker_)) square();
        switch (PointMarkerInnerOf(point_marker_)) {
            case PointMarkerInner::kBlank: break;
            case PointMarkerInner::kPlus: plus(); break;
            case PointMarkerInner::kX: xcross(); break;
            case PointMarkerInner::kBar: bar(); break;
            case PointMarkerInner::kDot:
            default: dot(); break;
        }
        return;
    }
    auto seg = [&](double x1, double y1, double x2, double y2) {
        StrokeSegment(Pt{x1, y1}, Pt{x2, y2}, color, 0.5, nullptr);
    };
    auto dot_circle = [&]() {
        std::vector<Pt> ring;
        constexpr int kSteps = 24;
        ring.reserve(kSteps);
        for (int i = 0; i < kSteps; ++i) {
            const double ang = kTwoPi * static_cast<double>(i) / kSteps;
            ring.push_back(Pt{c.x + 3.0 * std::cos(ang), c.y + 3.0 * std::sin(ang)});
        }
        FillRing(ring, color);
    };
    auto cross = [&]() {
        seg(c.x - 3.0, c.y, c.x + 3.0, c.y);
        seg(c.x, c.y - 3.0, c.x, c.y + 3.0);
    };
    auto filled_square = [&]() {
        std::vector<Pt> ring{
            Pt{c.x - 3.0, c.y - 3.0}, Pt{c.x + 3.0, c.y - 3.0},
            Pt{c.x + 3.0, c.y + 3.0}, Pt{c.x - 3.0, c.y + 3.0}};
        FillRing(ring, color);
    };
    switch (point_marker_) {
        case PointMarker::kDot:
        case PointMarker::kBlank:
            break;
        case PointMarker::kCross: cross(); break;
        case PointMarker::kX:
            seg(c.x - 3.0, c.y - 3.0, c.x + 3.0, c.y + 3.0);
            seg(c.x - 3.0, c.y + 3.0, c.x + 3.0, c.y - 3.0);
            break;
        case PointMarker::kBar: seg(c.x, c.y - 3.0, c.x, c.y + 3.0); break;
        case PointMarker::kCircle: dot_circle(); break;
        case PointMarker::kSquare: filled_square(); break;
        case PointMarker::kDouble:
            filled_square();
            dot_circle();
            break;
        default:

            if (PointMarkerHasCircle(point_marker_)) dot_circle();
            if (PointMarkerHasSquare(point_marker_)) filled_square();
            switch (PointMarkerInnerOf(point_marker_)) {
                case PointMarkerInner::kPlus: cross(); break;
                case PointMarkerInner::kX:
                    seg(c.x - 3.0, c.y - 3.0, c.x + 3.0, c.y + 3.0);
                    seg(c.x - 3.0, c.y + 3.0, c.x + 3.0, c.y - 3.0);
                    break;
                case PointMarkerInner::kBar: seg(c.x, c.y - 3.0, c.x, c.y + 3.0); break;
                case PointMarkerInner::kDot:
                case PointMarkerInner::kBlank:
                default: break;
            }
            break;
    }
    (void)fill;
}

void RasterDevice::DrawPolyline(std::span<const dwg::core::Vec2> points, bool closed,
                                const StrokeStyle& stroke, const FillStyle& fill) {
    if (points.empty()) return;
    std::vector<Pt> pts;
    pts.reserve(points.size());
    for (const auto& p : points) pts.push_back(ToOutput(p));
    if (!fill.none) {
        const std::uint32_t fill_color =
            fill.color == 0 ? ((stroke.by_layer || stroke.color == 0) ? default_ink_
                                                                      : (stroke.color & 0xFFFFFFu))
                            : (fill.color & 0xFFFFFFu);
        FillRing(pts, fill_color, nullptr, fill.opacity);
    }
    const std::uint32_t color =
        (stroke.by_layer || stroke.color == 0) ? default_ink_ : (stroke.color & 0xFFFFFFu);
    std::vector<double> dash;
    DashToPixels(stroke, dash);

    StrokePolyline(pts, closed, color, StrokeHalfWidth(stroke), dash.empty() ? nullptr : &dash);
    ++element_count_;
}

void RasterDevice::FillPolygon(std::span<const dwg::core::Vec2> ring, const FillStyle& fill) {
    if (ring.size() < 3) return;
    std::vector<Pt> pts;
    pts.reserve(ring.size());
    for (const auto& p : ring) pts.push_back(ToOutput(p));
    if (!fill.none) {
        FillRing(pts, fill.color == 0 ? default_ink_ : (fill.color & 0xFFFFFFu),
                 fill.stop_count == 2 ? &fill : nullptr, fill.opacity);
    }
    if (fill.stroked) StrokePolyline(pts, true, default_ink_, 0.5, nullptr);
    ++element_count_;
}

void RasterDevice::FillPolygonWithHoles(std::span<const std::vector<dwg::core::Vec2>> rings,
                                        const FillStyle& fill) {

    std::vector<std::vector<Pt>> pts;
    pts.reserve(rings.size());
    const std::vector<dwg::core::Vec2>* only = nullptr;
    for (const auto& ring : rings) {
        if (ring.size() < 3) continue;
        if (pts.empty()) only = &ring;
        std::vector<Pt> out;
        out.reserve(ring.size());
        for (const auto& p : ring) out.push_back(ToOutput(p));
        pts.push_back(std::move(out));
    }
    if (pts.empty()) return;
    if (pts.size() == 1) {
        FillPolygon(*only, fill);
        return;
    }
    std::vector<const std::vector<Pt>*> ptrs;
    ptrs.reserve(pts.size());
    for (const auto& r : pts) ptrs.push_back(&r);
    if (!fill.none)
        FillRings(ptrs, fill.color == 0 ? default_ink_ : (fill.color & 0xFFFFFFu),
                  fill.stop_count == 2 ? &fill : nullptr, fill.opacity);
    if (fill.stroked)
        for (const auto& r : pts) StrokePolyline(r, true, default_ink_, 0.5, nullptr);
    ++element_count_;
}

void RasterDevice::DrawPath(std::span<const PathSeg> segs, bool closed, const StrokeStyle& stroke,
                            const FillStyle& stroke_fill) {
    if (segs.empty()) return;
    const std::uint32_t color =
        (stroke.by_layer || stroke.color == 0) ? default_ink_ : (stroke.color & 0xFFFFFFu);
    std::vector<double> dash;
    DashToPixels(stroke, dash);

    std::vector<Pt> current;
    auto flush = [&](bool close_last) {
        if (current.size() >= 2) {
            if (!stroke_fill.none) {
                FillRing(current, stroke_fill.color == 0 ? color : (stroke_fill.color & 0xFFFFFFu),
                         nullptr, stroke_fill.opacity);
            }
            StrokePolyline(current, close_last, color, StrokeHalfWidth(stroke),
                           dash.empty() ? nullptr : &dash);
        } else if (current.size() == 1) {
            StrokePolyline(current, false, color, StrokeHalfWidth(stroke), nullptr);
        }
        current.clear();
    };

    for (const auto& seg : segs) {
        switch (seg.kind) {
            case PathSeg::Kind::kMove:
                flush(false);
                current.push_back(ToOutput(seg.point));
                break;
            case PathSeg::Kind::kLine:
                current.push_back(ToOutput(seg.point));
                break;
            case PathSeg::Kind::kArc: {
                if (seg.radius <= 0.0) break;

                const double sweep = SweepBetween(seg.start_angle, seg.end_angle);
                const double r_out = transform_.ApplyLength(seg.radius);
                const int steps = ClampSteps(std::ceil(sweep * r_out / 2.0), 8);
                if (current.empty()) {
                    current.push_back(ToOutput(dwg::core::Vec2{
                        seg.point.x + seg.radius * std::cos(seg.start_angle),
                        seg.point.y + seg.radius * std::sin(seg.start_angle)}));
                }
                for (int i = 1; i <= steps; ++i) {
                    const double ang =
                        seg.start_angle + sweep * static_cast<double>(i) / static_cast<double>(steps);
                    current.push_back(ToOutput(dwg::core::Vec2{
                        seg.point.x + seg.radius * std::cos(ang),
                        seg.point.y + seg.radius * std::sin(ang)}));
                }
                break;
            }
        }
    }
    flush(closed);
    ++element_count_;
}

void RasterDevice::DrawTextA(const TextRequest& request) { DrawText(request); }

void RasterDevice::DrawText(const TextRequest& request) {
    if (request.text.empty()) return;
    ++element_count_;

    TextRequest text = request;
    text.text = MTextWrap::Apply(text);

    const bool has_codes = text.text.find('\\') != std::string::npos ||
                           text.text.find("%%") != std::string::npos;
    if (!has_codes) {
        DrawTextLegacy(text);
        return;
    }
    const auto lines = MTextParser::Parse(text.text);
    if (lines.empty()) return;
    if (ShxRunsCovered(text, lines)) {
        DrawShxTextRuns(text, lines);
        return;
    }
    DrawTextRunsFallback(text, lines);
}

void RasterDevice::DrawTextLegacy(const TextRequest& text) {

    const ShxTextBackend shx_backend(text.main_font, text.big_font, text.width_factor,
                                     text.oblique_angle);
    const bool has_shx = text.main_font != nullptr || text.big_font != nullptr;

    std::unique_ptr<TtfFallbackTextBackend> ttf_backend;
    if (text.ttf_font != nullptr) {

        ttf_backend = MakeTtfFallbackBackend(text.ttf_font, text.ttf_cjk_font, text.width_factor,
                                             false, text.oblique_angle);
    }

    const TextBackend& backend = ttf_backend != nullptr
                                     ? static_cast<const TextBackend&>(*ttf_backend)
                                     : (has_shx ? static_cast<const TextBackend&>(shx_backend)
                                                : *this->text_);
    const std::uint32_t color = text.color == 0 ? default_ink_ : (text.color & 0xFFFFFFu);
    const auto anchor = ToOutput(text.anchor);
    const double height = transform_.ApplyLength(text.height > 0.0 ? text.height : 1.0);
    const double rot = -text.rotation;
    const double cs = std::cos(rot);
    const double sn = std::sin(rot);

    StrokeStyle text_stroke;
    text_stroke.width_px = text.stroke_width_px;
    const double text_half = std::max(
        StrokeHalfWidth(text_stroke), std::clamp(height * 0.012, 0.5, 0.9));

    const TextLayout lay = LayoutText(text, height);
    for (std::size_t li = 0; li < lay.lines.size(); ++li) {
        const std::string& ln = lay.lines[li];
        if (lay.BlankLine(li)) continue;
        const double line_width = backend.MeasureWidth(ln, height);
        double cursor = LineCursor(text.horizontal_align, line_width);
        if (text.align_horizontal_to_ink) {

            cursor = InkAlignCursor(MeasureInkSpan(backend, ln, height), text.horizontal_align,
                                    line_width);
        }
        const double baseline = -lay.Baseline(li);

        auto map = [&](double gx, double gy) {
            const double ox = gx + cursor;
            const double oy = -gy + baseline;
            return Pt{anchor.x + ox * cs - oy * sn, anchor.y + ox * sn + oy * cs};
        };

        std::size_t i = 0;
        while (i < ln.size()) {
            const auto b = static_cast<unsigned char>(ln[i]);
            char32_t cp = 0xFFFD;
            std::size_t len = 1;
            if (b < 0x80) {
                cp = b;
            } else if ((b & 0xE0) == 0xC0 && i + 1 < ln.size()) {
                cp = (static_cast<char32_t>(b & 0x1Fu) << 6) |
                     (static_cast<char32_t>(static_cast<unsigned char>(ln[i + 1]) & 0x3Fu));
                len = 2;
            } else if ((b & 0xF0) == 0xE0 && i + 2 < ln.size()) {
                cp = (static_cast<char32_t>(b & 0x0Fu) << 12) |
                     (static_cast<char32_t>(static_cast<unsigned char>(ln[i + 1]) & 0x3Fu) << 6) |
                     (static_cast<char32_t>(static_cast<unsigned char>(ln[i + 2]) & 0x3Fu));
                len = 3;
            } else if ((b & 0xF8) == 0xF0 && i + 3 < ln.size()) {
                cp = (static_cast<char32_t>(b & 0x07u) << 18) |
                     (static_cast<char32_t>(static_cast<unsigned char>(ln[i + 1]) & 0x3Fu) << 12) |
                     (static_cast<char32_t>(static_cast<unsigned char>(ln[i + 2]) & 0x3Fu) << 6) |
                     (static_cast<char32_t>(static_cast<unsigned char>(ln[i + 3]) & 0x3Fu));
                len = 4;
            }
            const GlyphOutline glyph = backend.GetGlyph(cp, height);
            if (ttf_backend != nullptr || glyph.filled) {

                std::vector<std::vector<Pt>> rings;
                for (const auto& pl : glyph.polylines) {
                    if (pl.size() < 3) continue;
                    std::vector<Pt> pts;
                    pts.reserve(pl.size());
                    for (const auto& g : pl) pts.push_back(map(g.x, g.y));
                    rings.push_back(std::move(pts));
                }
                if (!rings.empty()) {
                    std::vector<const std::vector<Pt>*> ptrs;
                    ptrs.reserve(rings.size());
                    for (const auto& r : rings) ptrs.push_back(&r);
                    FillRingsAA(ptrs, color);
                }
            } else {
                for (const auto& pl : glyph.polylines) {
                    std::vector<Pt> pts;
                    pts.reserve(pl.size());
                    for (const auto& g : pl) pts.push_back(map(g.x, g.y));
                    if (pts.size() >= 2)
                        StrokePolyline(pts, false, color, text_half, nullptr);
                }
            }
            cursor += glyph.advance;
            i += len;
        }
        if (text.underline || text.strike_through) {
            const double y = text.underline ? -height * 0.15 : -height * 0.5;
            const std::vector<Pt> pts{map(0.0, y), map(line_width, y)};
            StrokePolyline(pts, false, color, text_half, nullptr);
        }
    }
}

void RasterDevice::DrawShxTextRuns(const TextRequest& text, const std::vector<MTextLine>& lines) {
    const auto anchor = ToOutput(text.anchor);
    const double h = transform_.ApplyLength(text.height > 0.0 ? text.height : 1.0);
    StrokeStyle text_stroke;
    text_stroke.width_px = text.stroke_width_px;
    const double text_half = std::max(
        StrokeHalfWidth(text_stroke), std::clamp(h * 0.012, 0.5, 0.9));
    const double rot = -text.rotation;
    const double cs = std::cos(rot);
    const double sn = std::sin(rot);

    const auto block = ComputeBlockLayout(h, text.line_gap, text.vertical_align,
                                          static_cast<int>(lines.size()));
    const auto plans = PlanShxRunLines(lines, text, h, transform_.Scale(), dark_);
    for (std::size_t li = 0; li < plans.size(); ++li) {
        const MTextLinePlan& plan = plans[li];
        double cursor = 0.0;
        if (text.horizontal_align == 1 || text.horizontal_align == 4) cursor = -plan.width * 0.5;
        else if (text.horizontal_align == 2) cursor = -plan.width;
        if (text.align_horizontal_to_ink) {

            InkSpan span;
            double entry_x = 0.0;
            for (const auto& e : plan.entries) {
                for (const auto& glyph : ShxTextShapes::Glyphs(e.seg)) {
                    for (const auto& flat : glyph.strokes) {
                        for (std::size_t k = 0; k + 1 < flat.size(); k += 2)
                            AddInkX(span, entry_x + flat[k]);
                    }
                }
                entry_x += e.advance;
            }
            cursor = InkAlignCursor(span, text.horizontal_align, plan.width);
        }
        const double baseline_ly = block.LineBaseline(static_cast<int>(li));
        for (const auto& e : plan.entries) {
            const std::uint32_t color = e.color == 0 ? default_ink_ : (e.color & 0xFFFFFFu);
            for (const auto& glyph : ShxTextShapes::Glyphs(e.seg)) {
                std::vector<std::vector<Pt>> rings;
                for (const auto& flat : glyph.strokes) {
                    const std::size_t n = flat.size() / 2;
                    if (n < 2) continue;
                    std::vector<Pt> pts;
                    pts.reserve(n);
                    for (std::size_t k = 0; k < n; ++k) {
                        const double ox = cursor + flat[2 * k];
                        const double oy = -(baseline_ly + e.raise + flat[2 * k + 1]);
                        pts.push_back(Pt{anchor.x + ox * cs - oy * sn, anchor.y + ox * sn + oy * cs});
                    }
                    if (glyph.filled) {
                        if (pts.size() >= 3) rings.push_back(std::move(pts));
                    } else {
                        StrokePolyline(pts, false, color, text_half, nullptr);
                    }
                }
                if (!rings.empty()) {
                    std::vector<const std::vector<Pt>*> ptrs;
                    ptrs.reserve(rings.size());
                    for (const auto& r : rings) ptrs.push_back(&r);
                    FillRingsAA(ptrs, color);
                }
            }

            if (e.stack_bar_kind != 0 && e.advance > 0.0) {
                const auto at = [&](double ox, double ly_up) {
                    const double oy = -(baseline_ly + ly_up);
                    return Pt{anchor.x + ox * cs - oy * sn, anchor.y + ox * sn + oy * cs};
                };
                const double y0 = e.stack_bar_y - e.stack_bar_span;
                const double y1 = e.stack_bar_y + e.stack_bar_span;
                StrokePolyline({at(cursor, y0), at(cursor + e.advance, y1)}, false, color,
                               text_half, nullptr);
            }

            if (!e.is_stack && (e.underline || e.strike_through)) {
                const double y_up = e.underline ? -e.seg.cap_px * 0.15 : -e.seg.cap_px * 0.5;
                const double oy = -(baseline_ly + y_up);
                const auto at = [&](double ox) {
                    return Pt{anchor.x + ox * cs - oy * sn, anchor.y + ox * sn + oy * cs};
                };
                const std::vector<Pt> pts{at(cursor), at(cursor + e.advance)};
                StrokePolyline(pts, false, color, text_half, nullptr);
            }
            cursor += e.advance;
        }
    }
}

void RasterDevice::DrawTextRunsFallback(const TextRequest& text,
                                        const std::vector<MTextLine>& lines) {

    const ShxTextBackend shx_backend(text.main_font, text.big_font, text.width_factor,
                                     text.oblique_angle);
    std::unique_ptr<TtfFallbackTextBackend> ttf_backend;
    if (text.ttf_font != nullptr) {
        ttf_backend = MakeTtfFallbackBackend(text.ttf_font, text.ttf_cjk_font, text.width_factor,
                                             false, text.oblique_angle);
    }
    const TextBackend& backend = ttf_backend != nullptr
                                     ? static_cast<const TextBackend&>(*ttf_backend)
                                     : ((text.main_font != nullptr || text.big_font != nullptr)
                                            ? static_cast<const TextBackend&>(shx_backend)
                                            : *this->text_);

    std::vector<std::unique_ptr<TextBackend>> run_owned_backends;
    std::unordered_map<std::string, const TextBackend*> run_font_cache;
    const auto fmt_run_double = [](double v) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.17g", v);
        return std::string(buf);
    };
    const auto run_backend = [&](const MTextRun& run) -> const TextBackend* {
        if (run.font_spec.empty() && !run.has_width_factor && !run.has_oblique) return &backend;
        const double wf = detail::RunWidthFactor(text, run);
        const double oblique = detail::RunObliqueAngle(text, run);
        const std::string key = run.font_spec + (run.bold ? "|b1" : "|b0") +
                                (run.italic ? "|i1" : "|i0") +
                                "|c" + std::to_string(run.charset) +
                                "|w" + fmt_run_double(wf) +
                                "|q" + fmt_run_double(oblique);
        const auto cached = run_font_cache.find(key);
        if (cached != run_font_cache.end()) return cached->second;
        auto store = [&](std::unique_ptr<TextBackend> owned) {
            run_owned_backends.push_back(std::move(owned));
            const TextBackend* ptr = run_owned_backends.back().get();
            run_font_cache.emplace(key, ptr);
            return ptr;
        };
        if (!run.font_spec.empty() && MTextParser::IsNonShxRunFont(run.font_spec)) {
            auto pair = StyleTtfFonts::ResolveFamily(run.font_spec, run.bold, run.italic,
                                                     run.charset);
            if (pair.primary != nullptr) {
                if (auto owned = MakeTtfFallbackBackend(pair.primary, pair.cjk, wf, false,
                                                        oblique)) {
                    return store(std::move(owned));
                }
            }
            run_font_cache.emplace(key, &backend);
            return &backend;
        }
        if (text.ttf_font != nullptr) {
            if (auto owned = MakeTtfFallbackBackend(text.ttf_font, text.ttf_cjk_font, wf, false,
                                                    oblique)) {
                return store(std::move(owned));
            }
        } else if (text.main_font != nullptr || text.big_font != nullptr) {
            return store(std::make_unique<ShxTextBackend>(text.main_font, text.big_font, wf,
                                                          oblique));
        }
        run_font_cache.emplace(key, &backend);
        return &backend;
    };
    StrokeStyle text_stroke;
    text_stroke.width_px = text.stroke_width_px;
    const auto anchor = ToOutput(text.anchor);
    const double h = transform_.ApplyLength(text.height > 0.0 ? text.height : 1.0);
    const double text_half = std::max(
        StrokeHalfWidth(text_stroke), std::clamp(h * 0.012, 0.5, 0.9));
    const double rot = -text.rotation;
    const double cs = std::cos(rot);
    const double sn = std::sin(rot);
    const auto block = ComputeBlockLayout(h, text.line_gap, text.vertical_align,
                                          static_cast<int>(lines.size()));
    const double world_to_px = transform_.Scale();
    struct FallbackSeg {
        std::string text;
        double cap = 0.0;
        double advance = 0.0;
        double raise = 0.0;
        std::uint32_t color = 0;
        bool underline = false;
        bool strike = false;
        bool is_stack = false;
        char stack_bar_kind = 0;
        double stack_bar_y = 0.0;
        double stack_bar_span = 0.0;
        double stack_bar_width = 0.0;
        const TextBackend* backend = nullptr;
    };
    for (std::size_t li = 0; li < lines.size(); ++li) {
        std::vector<FallbackSeg> segs;
        double line_width = 0.0;
        for (const auto& run : lines[li].runs) {
            const double cap = run.has_absolute_height ? run.absolute_height * world_to_px
                                                       : h * run.height_scale;
            const double run_cap = cap > 0.0 ? cap : h;
            const TextBackend* seg_backend = run_backend(run);
            const std::uint32_t color =
                run.has_aci
                    ? AdaptInkForBackground(AciRgb(static_cast<std::uint16_t>(run.aci)), dark_)
                    : (text.color & 0xFFFFFFu);
            if (run.IsStack() && run.stack_kind == '^' && !run.stack_top.empty() &&
                !run.stack_bottom.empty()) {

                FallbackSeg top;
                top.text = run.stack_top;
                top.cap = run_cap;
                top.backend = seg_backend;
                top.color = color;
                top.raise = run_cap;
                top.advance = 0.0;
                top.is_stack = true;
                FallbackSeg bottom = top;
                bottom.text = run.stack_bottom;
                bottom.raise = 0.0;
                const double w_top = seg_backend->MeasureWidth(run.stack_top, run_cap);
                const double w_bot = seg_backend->MeasureWidth(run.stack_bottom, run_cap);
                bottom.advance = std::max(w_top, w_bot);
                line_width += bottom.advance;
                segs.push_back(std::move(top));
                segs.push_back(std::move(bottom));
                continue;
            }
            if (run.IsStack() && (run.stack_kind == '/' || run.stack_kind == '#') &&
                !run.stack_top.empty() && !run.stack_bottom.empty()) {

                FallbackSeg top;
                top.text = run.stack_top;
                top.cap = run_cap;
                top.backend = seg_backend;
                top.color = color;
                top.raise = 0.5 * run_cap;
                top.advance = 0.0;
                top.is_stack = true;
                FallbackSeg bottom = top;
                bottom.text = run.stack_bottom;
                bottom.raise = -0.5 * run_cap;
                const double w_top = seg_backend->MeasureWidth(run.stack_top, run_cap);
                const double w_bot = seg_backend->MeasureWidth(run.stack_bottom, run_cap);
                const double block_w = std::max(w_top, w_bot);
                bottom.advance = block_w;
                FallbackSeg bar = top;
                bar.text.clear();
                bar.raise = 0.0;
                bar.advance = 0.0;
                bar.stack_bar_kind = run.stack_kind;
                bar.stack_bar_y = 0.5 * run_cap;
                bar.stack_bar_span = run.stack_kind == '#' ? 0.6 * run_cap : 0.0;
                bar.stack_bar_width = block_w;
                line_width += block_w;
                segs.push_back(std::move(top));
                segs.push_back(std::move(bar));
                segs.push_back(std::move(bottom));
                continue;
            }
            const std::string s =
                run.IsStack() ? run.stack_top + "/" + run.stack_bottom : run.text;
            if (s.empty()) continue;
            FallbackSeg seg;
            seg.text = s;
            seg.cap = run_cap;
            seg.backend = seg_backend;
            seg.advance = seg_backend->MeasureWidth(s, run_cap);
            seg.color = color;
            seg.underline = run.underline;
            seg.strike = run.strike_through;
            line_width += seg.advance;
            segs.push_back(std::move(seg));
        }
        double cursor = 0.0;
        if (text.horizontal_align == 1 || text.horizontal_align == 4) cursor = -line_width * 0.5;
        else if (text.horizontal_align == 2) cursor = -line_width;
        if (text.align_horizontal_to_ink) {

            InkSpan span;
            double seg_x = 0.0;
            for (const auto& seg : segs) {
                const TextBackend& seg_backend = seg.backend != nullptr ? *seg.backend : backend;
                double glyph_x = seg_x;
                for (const char32_t cp : ShxTextShapes::DecodeUtf8(seg.text)) {
                    const GlyphOutline glyph = seg_backend.GetGlyph(cp, seg.cap);
                    AddGlyphInk(span, glyph, glyph_x);
                    glyph_x += glyph.advance;
                }
                seg_x += seg.advance;
            }
            cursor = InkAlignCursor(span, text.horizontal_align, line_width);
        }
        const double baseline_ly = block.LineBaseline(static_cast<int>(li));
        for (const auto& seg : segs) {
            const std::uint32_t color = seg.color == 0 ? default_ink_ : (seg.color & 0xFFFFFFu);
            const TextBackend& seg_backend = seg.backend != nullptr ? *seg.backend : backend;
            const bool seg_is_ttf = seg_backend.Name() == "TtfFallbackTextBackend" ||
                                    seg_backend.Name() == "TtfTextBackend";
            const double seg_start = cursor;
            const double seg_baseline = baseline_ly + seg.raise;
            for (const char32_t cp : ShxTextShapes::DecodeUtf8(seg.text)) {
                const GlyphOutline glyph = seg_backend.GetGlyph(cp, seg.cap);
                if (ttf_backend != nullptr || seg_is_ttf || glyph.filled) {
                    std::vector<std::vector<Pt>> rings;
                    for (const auto& pl : glyph.polylines) {
                        if (pl.size() < 3) continue;
                        std::vector<Pt> pts;
                        pts.reserve(pl.size());
                        for (const auto& g : pl) {
                            const double ox = cursor + g.x;
                            const double oy = -(seg_baseline + g.y);
                            pts.push_back(
                                Pt{anchor.x + ox * cs - oy * sn, anchor.y + ox * sn + oy * cs});
                        }
                        rings.push_back(std::move(pts));
                    }
                    if (!rings.empty()) {
                        std::vector<const std::vector<Pt>*> ptrs;
                        ptrs.reserve(rings.size());
                        for (const auto& r : rings) ptrs.push_back(&r);
                        FillRingsAA(ptrs, color);
                    }
                } else {
                    for (const auto& pl : glyph.polylines) {
                        std::vector<Pt> pts;
                        pts.reserve(pl.size());
                        for (const auto& g : pl) {
                            const double ox = cursor + g.x;
                            const double oy = -(seg_baseline + g.y);
                            pts.push_back(
                                Pt{anchor.x + ox * cs - oy * sn, anchor.y + ox * sn + oy * cs});
                        }
                        if (pts.size() >= 2)
                            StrokePolyline(pts, false, color, text_half, nullptr);
                    }
                }
                cursor += glyph.advance;
            }
            if (seg.stack_bar_kind != 0 && seg.stack_bar_width > 0.0) {
                const auto at = [&](double ox, double ly_up) {
                    const double oy = -(baseline_ly + ly_up);
                    return Pt{anchor.x + ox * cs - oy * sn, anchor.y + ox * sn + oy * cs};
                };
                const double y0 = seg.stack_bar_y - seg.stack_bar_span;
                const double y1 = seg.stack_bar_y + seg.stack_bar_span;
                StrokePolyline({at(seg_start, y0), at(seg_start + seg.stack_bar_width, y1)},
                               false, color, text_half, nullptr);
            }
            if (!seg.is_stack && (seg.underline || seg.strike)) {
                const double y_up = seg.underline ? -seg.cap * 0.15 : -seg.cap * 0.5;
                const double oy = -(baseline_ly + y_up);
                const auto at = [&](double ox) {
                    return Pt{anchor.x + ox * cs - oy * sn, anchor.y + ox * sn + oy * cs};
                };
                const std::vector<Pt> pts{at(seg_start), at(seg_start + seg.advance)};
                StrokePolyline(pts, false, color, text_half, nullptr);
            }
            cursor = seg_start + seg.advance;
        }
    }
}

}
