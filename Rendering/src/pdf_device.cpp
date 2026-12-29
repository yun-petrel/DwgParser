#include "dwg/rendering/pdf_device.hpp"

#include "dwg/rendering/arc_sweep.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iomanip>
#include <locale>
#include <memory>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "dwg/rendering/zlib_deflate.hpp"
#include "dwg/rendering/aci_palette.hpp"
#include "dwg/rendering/mtext_layout.hpp"
#include "dwg/rendering/mtext_wrap.hpp"
#include "dwg/rendering/shx_text_shapes.hpp"
#include "dwg/rendering/style_ttf_fonts.hpp"
#include "dwg/rendering/text_layout.hpp"
#include "mtext_run_style.hpp"
#include "text_ink_span.hpp"

namespace dwg::rendering {
namespace {

constexpr double kTwoPi = 6.283185307179586476925286766559;
constexpr double kQuarterTurn = 1.5707963267948966192313216916398;

}

std::string PdfDevice::Number(double v) {

    if (!std::isfinite(v)) return "0";
    std::ostringstream os;

    os.imbue(std::locale::classic());
    os << std::fixed << std::setprecision(4) << v;
    std::string s = os.str();
    while (!s.empty() && s.back() == '0') s.pop_back();
    if (!s.empty() && s.back() == '.') s.pop_back();
    if (s.empty() || s == "-") s = "0";
    return s;
}

std::string PdfDevice::Point(const dwg::core::Vec2& world) const {
    const auto p = transform_.Apply(world);
    return Number(p.x) + " " + Number(p.y);
}

std::string PdfDevice::Rgb(std::uint32_t color) {
    const double r = static_cast<double>((color >> 16) & 0xFFu) / 255.0;
    const double g = static_cast<double>((color >> 8) & 0xFFu) / 255.0;
    const double b = static_cast<double>(color & 0xFFu) / 255.0;
    return Number(r) + " " + Number(g) + " " + Number(b);
}

void PdfDevice::SetStrokeState(const StrokeStyle& stroke, std::uint32_t default_color) {
    const std::uint32_t ink =
        (stroke.by_layer || stroke.color == 0) ? default_color : (stroke.color & 0xFFFFFFu);
    content_ << Rgb(ink) << " RG\n";

    const double w = stroke.width_px > 0
                         ? static_cast<double>(stroke.width_px) * 72.0 / 200.0
                         : (stroke.width > 0.0 ? transform_.ApplyLength(stroke.width) : 0.0);
    content_ << Number(w) << " w\n";
    if (stroke.dash_pattern.empty()) {
        content_ << "[] 0 d\n";
    } else {

        content_ << '[';
        for (double d : stroke.dash_pattern)
            content_ << Number(transform_.ApplyLength(std::abs(d))) << ' ';
        content_ << "] 0 d\n";
    }
}

void PdfDevice::SetFillState(const FillStyle& fill) {
    if (fill.none) return;

    const double op = std::min(1.0, std::max(0.0, fill.opacity));
    if (op < 1.0) content_ << "/G" << RegisterExtGState(op) << " gs\n";
    const std::uint32_t ink = fill.color == 0 ? default_ink_ : (fill.color & 0xFFFFFFu);
    content_ << Rgb(ink) << " rg\n";
}

int PdfDevice::RegisterExtGState(double opacity) {
    ext_g_states_.push_back(opacity);
    return static_cast<int>(ext_g_states_.size());
}

void PdfDevice::Paint(const FillStyle& fill) {
    if (fill.none) content_ << "S\n";
    else if (fill.stroked) content_ << "B\n";
    else content_ << "f\n";
}

std::string PdfDevice::RegisterShading(
    const FillStyle& fill,
    const std::vector<const std::vector<dwg::core::Vec2>*>& rings) {
    PendingShading s;
    double lo_x = 0.0, hi_x = 0.0, lo_y = 0.0, hi_y = 0.0;
    bool first = true;
    for (const auto* ring : rings) {
        for (const auto& world : *ring) {
            const auto p = transform_.Apply(world);
            if (first) {
                lo_x = hi_x = p.x;
                lo_y = hi_y = p.y;
                first = false;
            } else {
                lo_x = std::min(lo_x, p.x);
                hi_x = std::max(hi_x, p.x);
                lo_y = std::min(lo_y, p.y);
                hi_y = std::max(hi_y, p.y);
            }
        }
    }
    const double rad = fill.gradient_angle * 3.14159265358979323846 / 180.0;
    const double dx = std::cos(rad);
    const double dy = -std::sin(rad);
    const double cx = (lo_x + hi_x) / 2.0;
    const double cy = (lo_y + hi_y) / 2.0;
    const double axis = std::abs((hi_x - lo_x) * dx) + std::abs((hi_y - lo_y) * dy);
    s.coords[0] = cx - dx * axis / 2.0;
    s.coords[1] = cy - dy * axis / 2.0;
    s.coords[2] = cx + dx * axis / 2.0;
    s.coords[3] = cy + dy * axis / 2.0;
    const auto c0 = fill.stops[0].color & 0xFFFFFFu;
    const auto c1 = fill.stops[1].color & 0xFFFFFFu;
    s.c0[0] = static_cast<double>((c0 >> 16) & 0xFFu) / 255.0;
    s.c0[1] = static_cast<double>((c0 >> 8) & 0xFFu) / 255.0;
    s.c0[2] = static_cast<double>(c0 & 0xFFu) / 255.0;
    s.c1[0] = static_cast<double>((c1 >> 16) & 0xFFu) / 255.0;
    s.c1[1] = static_cast<double>((c1 >> 8) & 0xFFu) / 255.0;
    s.c1[2] = static_cast<double>(c1 & 0xFFu) / 255.0;
    s.domain[0] = fill.stops[0].shift;
    s.domain[1] = fill.stops[1].shift;
    shadings_.push_back(s);
    return "/Sh" + std::to_string(shadings_.size());
}

void PdfDevice::EmitArc(const dwg::core::Vec2& center, double radius, double start_angle,
                        double end_angle, bool move_to_start) {
    if (!(radius > 0.0)) return;

    double sweep = SweepBetween(start_angle, end_angle);
    if (!std::isfinite(sweep)) return;
    if (sweep <= 0.0) return;

    const int segments =
        static_cast<int>(std::clamp(std::ceil(sweep / kQuarterTurn), 1.0, 4096.0));
    const double step = sweep / static_cast<double>(segments);
    const double k = 4.0 / 3.0 * std::tan(step / 4.0);
    const dwg::core::Vec2 first{center.x + radius * std::cos(start_angle),
                                center.y + radius * std::sin(start_angle)};
    if (move_to_start) content_ << Point(first) << " m\n";
    for (int i = 0; i < segments; ++i) {
        const double a0 = start_angle + step * i;
        const double a1 = a0 + step;

        const dwg::core::Vec2 s0{center.x + radius * std::cos(a0),
                                 center.y + radius * std::sin(a0)};
        const dwg::core::Vec2 e1{center.x + radius * std::cos(a1),
                                 center.y + radius * std::sin(a1)};
        const dwg::core::Vec2 c1{s0.x + k * radius * -std::sin(a0),
                                 s0.y + k * radius * std::cos(a0)};
        const dwg::core::Vec2 c2{e1.x - k * radius * -std::sin(a1),
                                 e1.y - k * radius * std::cos(a1)};
        content_ << Point(c1) << ' ' << Point(c2) << ' ' << Point(e1) << " c\n";
    }
}

void PdfDevice::BeginPass(const Viewport& viewport) {
    viewport_ = viewport;
    transform_ = ViewTransform::From(viewport);
    default_ink_ = dark_ ? 0xFFFFFFu : 0x000000u;
    content_.str({});
    content_.clear();
    shadings_.clear();
    ext_g_states_.clear();
    element_count_ = 0;
    clip_depth_ = 0;
    ++pass_count_;
    const double w = viewport.output_width > 0.0 ? viewport.output_width : 100.0;
    const double h = viewport.output_height > 0.0 ? viewport.output_height : 100.0;

    content_ << "q\n1 0 0 -1 0 " << Number(h) << " cm\n";

    if (dark_) {
        content_ << Number(0) << ' ' << Number(0) << ' ' << Number(w) << ' ' << Number(h)
                 << " re\n" << Rgb(0x1E1E1Eu) << " rg\nf\n";
    }
    pass_open_ = true;
}

void PdfDevice::EndPass() {
    while (clip_depth_ > 0) {
        content_ << "Q\n";
        --clip_depth_;
    }
    content_ << "Q\n";
    pass_open_ = false;
}

void PdfDevice::PushClipRect(const dwg::core::Vec2& corner_a,
                             const dwg::core::Vec2& corner_b) {
    const auto pa = transform_.Apply(corner_a);
    const auto pb = transform_.Apply(corner_b);
    const double min_x = std::min(pa.x, pb.x);
    const double max_x = std::max(pa.x, pb.x);
    const double min_y = std::min(pa.y, pb.y);
    const double max_y = std::max(pa.y, pb.y);

    content_ << "q\n" << Number(min_x) << ' ' << Number(min_y) << ' '
             << Number(max_x - min_x) << ' ' << Number(max_y - min_y) << " re\nW n\n";
    ++clip_depth_;
}

void PdfDevice::PopClip() {
    if (clip_depth_ > 0) {
        content_ << "Q\n";
        --clip_depth_;
    }
}

void PdfDevice::DrawLine(const dwg::core::Vec2& a, const dwg::core::Vec2& b,
                         const StrokeStyle& stroke) {
    content_ << "q\n";
    SetStrokeState(stroke, default_ink_);
    content_ << Point(a) << " m\n" << Point(b) << " l\nS\nQ\n";
    ++element_count_;
}

void PdfDevice::DrawRect(const dwg::core::Vec2& corner_a, const dwg::core::Vec2& corner_b,
                         const StrokeStyle& stroke) {
    const auto pa = transform_.Apply(corner_a);
    const auto pb = transform_.Apply(corner_b);
    content_ << "q\n";
    SetStrokeState(stroke, default_ink_);
    content_ << Number(std::min(pa.x, pb.x)) << ' ' << Number(std::min(pa.y, pb.y)) << ' '
             << Number(std::abs(pb.x - pa.x)) << ' ' << Number(std::abs(pb.y - pa.y))
             << " re\nS\nQ\n";
    ++element_count_;
}

void PdfDevice::DrawArc(const dwg::core::Vec2& center, double radius, double start_angle,
                        double end_angle, const StrokeStyle& stroke) {
    content_ << "q\n";
    SetStrokeState(stroke, default_ink_);
    EmitArc(center, radius, start_angle, end_angle, true);
    content_ << "S\nQ\n";
    ++element_count_;
}

void PdfDevice::DrawCircle(const dwg::core::Vec2& center, double radius,
                           const StrokeStyle& stroke, const FillStyle& fill) {
    content_ << "q\n";
    SetStrokeState(stroke, default_ink_);
    SetFillState(fill);
    EmitArc(center, radius, 0.0, kTwoPi, true);
    content_ << "h\n";
    Paint(fill);
    content_ << "Q\n";
    ++element_count_;
}

void PdfDevice::SetPointMarker(PointMarker marker) noexcept { point_marker_ = marker; }

void PdfDevice::DrawPointMarker(const dwg::core::Vec2& center, const StrokeStyle& stroke,
                                const FillStyle& fill, double radius_world) {
    const auto c = transform_.Apply(center);
    const std::uint32_t color = (stroke.by_layer || stroke.color == 0)
                                    ? default_ink_
                                    : (stroke.color & 0xFFFFFFu);
    const double scale = transform_.Scale() > 1e-9 ? transform_.Scale() : 1.0;
    if (radius_world > 0.0) {
        const double arm = std::max(radius_world * scale, 0.5);
        auto line = [&](double x1, double y1, double x2, double y2) {
            content_ << "q\n" << Rgb(color) << " RG\n1 w\n[] 0 d\n" << Number(x1) << ' '
                     << Number(y1) << " m\n" << Number(x2) << ' ' << Number(y2) << " l\nS\nQ\n";
            ++element_count_;
        };
        auto dot = [&]() {
            content_ << "q\n" << Rgb(color) << " rg\n" << Number(c.x - 0.5) << ' '
                     << Number(c.y - 0.5) << " 1 1 re\nf\nQ\n";
            ++element_count_;
        };
        auto ring = [&]() {
            content_ << "q\n" << Rgb(color) << " RG\n1 w\n[] 0 d\n";
            EmitArc(center, radius_world, 0.0, kTwoPi, true);
            content_ << "S\nQ\n";
            ++element_count_;
        };
        auto square = [&]() {
            content_ << "q\n" << Rgb(color) << " RG\n1 w\n[] 0 d\n" << Number(c.x - arm) << ' '
                     << Number(c.y - arm) << ' ' << Number(2 * arm) << ' ' << Number(2 * arm)
                     << " re\nS\nQ\n";
            ++element_count_;
        };
        auto plus = [&]() {
            const double h = 2.0 * arm;
            line(c.x - h, c.y, c.x + h, c.y);
            line(c.x, c.y - h, c.x, c.y + h);
        };
        auto xcross = [&]() {
            const double d = arm * 1.4142135623730951;
            line(c.x - d, c.y - d, c.x + d, c.y + d);
            line(c.x - d, c.y + d, c.x + d, c.y - d);
        };
        auto bar = [&]() {
            const double h = 0.5 * arm;
            line(c.x, c.y - h, c.x, c.y + h);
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
        (void)fill;
        return;
    }
    const double arm = 3.0;
    auto seg = [&](double x1, double y1, double x2, double y2) {
        content_ << Number(x1) << ' ' << Number(y1) << " m\n" << Number(x2) << ' '
                 << Number(y2) << " l\nS\n";
    };
    auto dot_circle = [&]() {
        content_ << "q\n" << Rgb(color) << " rg\n";
        content_ << Point(center) << " m\n";
        constexpr int kSteps = 24;
        const double r_world = arm / scale;
        for (int i = 1; i <= kSteps; ++i) {
            const double ang = kTwoPi * static_cast<double>(i) / kSteps;
            const dwg::core::Vec2 p{center.x + r_world * std::cos(ang),
                                    center.y + r_world * std::sin(ang)};
            content_ << Point(p) << " l\n";
        }
        content_ << "h\nf\nQ\n";
    };
    auto cross = [&]() {
        content_ << "q\n" << Rgb(color) << " RG\n" << Number(1.0) << " w\n[] 0 d\n";
        seg(c.x - arm, c.y, c.x + arm, c.y);
        seg(c.x, c.y - arm, c.x, c.y + arm);
        content_ << "Q\n";
    };
    switch (point_marker_) {
        case PointMarker::kDot:
        case PointMarker::kBlank:
            break;
        case PointMarker::kCross: cross(); break;
        case PointMarker::kX:
            content_ << "q\n" << Rgb(color) << " RG\n1 w\n[] 0 d\n";
            seg(c.x - arm, c.y - arm, c.x + arm, c.y + arm);
            seg(c.x - arm, c.y + arm, c.x + arm, c.y - arm);
            content_ << "Q\n";
            break;
        case PointMarker::kBar:
            content_ << "q\n" << Rgb(color) << " RG\n1 w\n[] 0 d\n";
            seg(c.x, c.y - arm, c.x, c.y + arm);
            content_ << "Q\n";
            break;
        case PointMarker::kCircle: dot_circle(); break;
        case PointMarker::kSquare:
            content_ << "q\n" << Rgb(color) << " rg\n";
            content_ << Number(c.x - arm) << ' ' << Number(c.y - arm) << ' ' << Number(2 * arm)
                     << ' ' << Number(2 * arm) << " re\nf\nQ\n";
            break;
        case PointMarker::kDouble:
            dot_circle();
            cross();
            break;
        default:
            if (PointMarkerHasCircle(point_marker_)) dot_circle();
            if (PointMarkerHasSquare(point_marker_)) {
                content_ << "q\n" << Rgb(color) << " rg\n";
                content_ << Number(c.x - arm) << ' ' << Number(c.y - arm) << ' '
                         << Number(2 * arm) << ' ' << Number(2 * arm) << " re\nf\nQ\n";
            }
            switch (PointMarkerInnerOf(point_marker_)) {
                case PointMarkerInner::kPlus: cross(); break;
                case PointMarkerInner::kX:
                    content_ << "q\n" << Rgb(color) << " RG\n1 w\n[] 0 d\n";
                    seg(c.x - arm, c.y - arm, c.x + arm, c.y + arm);
                    seg(c.x - arm, c.y + arm, c.x + arm, c.y - arm);
                    content_ << "Q\n";
                    break;
                case PointMarkerInner::kBar:
                    content_ << "q\n" << Rgb(color) << " RG\n1 w\n[] 0 d\n";
                    seg(c.x, c.y - arm, c.x, c.y + arm);
                    content_ << "Q\n";
                    break;
                case PointMarkerInner::kDot:
                case PointMarkerInner::kBlank:
                default: break;
            }
            break;
    }
    (void)fill;
}

void PdfDevice::DrawPolyline(std::span<const dwg::core::Vec2> points, bool closed,
                             const StrokeStyle& stroke, const FillStyle& fill) {
    if (points.empty()) return;
    content_ << "q\n";
    SetStrokeState(stroke, default_ink_);
    SetFillState(fill);
    content_ << Point(points[0]) << " m\n";
    for (std::size_t i = 1; i < points.size(); ++i) content_ << Point(points[i]) << " l\n";
    if (closed) content_ << "h\n";
    Paint(fill);
    content_ << "Q\n";
    ++element_count_;
}

void PdfDevice::FillPolygon(std::span<const dwg::core::Vec2> ring, const FillStyle& fill) {
    if (ring.empty()) return;
    content_ << "q\n";
    const StrokeStyle none;
    SetStrokeState(none, default_ink_);

    if (!fill.none && fill.stop_count == 2) {
        const std::vector<dwg::core::Vec2> ring_copy(ring.begin(), ring.end());
        const std::vector<const std::vector<dwg::core::Vec2>*> rings{&ring_copy};
        content_ << RegisterShading(fill, rings) << " scn\n";
    } else {
        SetFillState(fill);
    }
    content_ << Point(ring[0]) << " m\n";
    for (std::size_t i = 1; i < ring.size(); ++i) content_ << Point(ring[i]) << " l\n";
    content_ << "h\n";
    Paint(fill);
    content_ << "Q\n";
    ++element_count_;
}

void PdfDevice::FillPolygonWithHoles(std::span<const std::vector<dwg::core::Vec2>> rings,
                                     const FillStyle& fill) {
    std::vector<const std::vector<dwg::core::Vec2>*> keep;
    keep.reserve(rings.size());
    for (const auto& ring : rings)
        if (ring.size() >= 3) keep.push_back(&ring);
    if (keep.empty()) return;
    if (keep.size() == 1) {
        FillPolygon(*keep.front(), fill);
        return;
    }
    content_ << "q\n";
    const StrokeStyle none;
    SetStrokeState(none, default_ink_);

    if (!fill.none && fill.stop_count == 2) {
        content_ << RegisterShading(fill, keep) << " scn\n";
    } else {
        SetFillState(fill);
    }
    for (const auto* ring : keep) {
        content_ << Point((*ring)[0]) << " m\n";
        for (std::size_t i = 1; i < ring->size(); ++i) content_ << Point((*ring)[i]) << " l\n";
        content_ << "h\n";
    }

    if (fill.none) content_ << "S\n";
    else if (fill.stroked) content_ << "B*\n";
    else content_ << "f*\n";
    content_ << "Q\n";
    ++element_count_;
}

void PdfDevice::DrawPath(std::span<const PathSeg> segs, bool closed, const StrokeStyle& stroke,
                         const FillStyle& fill) {
    if (segs.empty()) return;
    content_ << "q\n";
    SetStrokeState(stroke, default_ink_);
    SetFillState(fill);
    for (const auto& seg : segs) {
        switch (seg.kind) {
            case PathSeg::Kind::kMove: content_ << Point(seg.point) << " m\n"; break;
            case PathSeg::Kind::kLine: content_ << Point(seg.point) << " l\n"; break;
            case PathSeg::Kind::kArc:

                EmitArc(seg.point, seg.radius, seg.start_angle, seg.end_angle, true);
                break;
        }
    }
    if (closed) content_ << "h\n";
    Paint(fill);
    content_ << "Q\n";
    ++element_count_;
}

void PdfDevice::EmitTextStrokes(const TextRequest& text) {

    const ShxTextBackend shx_backend(text.main_font, text.big_font, text.width_factor,
                                     text.oblique_angle);
    const bool has_shx = text.main_font != nullptr || text.big_font != nullptr;

    std::unique_ptr<TtfFallbackTextBackend> ttf_backend;
    if (text.ttf_font != nullptr) {
        ttf_backend =
            detail::MakeTtfFallbackBackend(text.ttf_font, text.ttf_cjk_font, text.width_factor,
                                           false, text.oblique_angle);
    }
    const TextBackend& backend =
        ttf_backend != nullptr
            ? static_cast<const TextBackend&>(*ttf_backend)
            : (has_shx ? static_cast<const TextBackend&>(shx_backend) : *this->text_);
    const auto anchor = transform_.Apply(text.anchor);
    const double height = transform_.ApplyLength(text.height > 0.0 ? text.height : 1.0);
    const double rot = -text.rotation;
    const double cs = std::cos(rot);
    const double sn = std::sin(rot);
    const std::uint32_t fill_color =
        text.color == 0 ? default_ink_ : (text.color & 0xFFFFFFu);
    std::uint32_t last_fill_color = 0xFFFFFFFFu;

    const TextLayout lay = LayoutText(text, height);
    for (std::size_t li = 0; li < lay.lines.size(); ++li) {
        const std::string& ln = lay.lines[li];
        if (lay.BlankLine(li)) continue;
        const double line_width = backend.MeasureWidth(ln, height);
        double cursor = LineCursor(text.horizontal_align, line_width);
        if (text.align_horizontal_to_ink) {

            cursor = detail::InkAlignCursor(
                detail::MeasureInkSpan(backend, ln, height), text.horizontal_align, line_width);
        }
        const double baseline = -lay.Baseline(li);

        auto map = [&](double gx, double gy) {
            const double ox = gx + cursor;
            const double oy = -gy + baseline;
            return dwg::core::Vec2{anchor.x + ox * cs - oy * sn,
                                   anchor.y + ox * sn + oy * cs};
        };
        auto put = [&](const dwg::core::Vec2& p) {
            content_ << Number(p.x) << ' ' << Number(p.y);
        };

        const bool fill_mode = ttf_backend != nullptr;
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
            if (fill_mode) {
                bool any = false;
                for (const auto& pl : glyph.polylines) {
                    if (pl.size() < 3) continue;
                    if (fill_color != last_fill_color) {
                        content_ << Rgb(fill_color) << " rg\n";
                        last_fill_color = fill_color;
                    }
                    put(map(pl[0].x, pl[0].y));
                    content_ << " m\n";
                    for (std::size_t k = 1; k < pl.size(); ++k) {
                        put(map(pl[k].x, pl[k].y));
                        content_ << " l\n";
                    }
                    content_ << "h\n";
                    any = true;
                }
                if (any) content_ << "f\n";
            } else {
                for (const auto& pl : glyph.polylines) {
                    if (pl.size() < 2) continue;
                    put(map(pl[0].x, pl[0].y));
                    content_ << " m\n";
                    for (std::size_t k = 1; k < pl.size(); ++k) {
                        put(map(pl[k].x, pl[k].y));
                        content_ << " l\n";
                    }
                }
            }
            cursor += glyph.advance;
            i += len;
        }
        if (text.underline || text.strike_through) {
            const double y = text.underline ? -height * 0.15 : -height * 0.5;
            put(map(0.0, y));
            content_ << " m\n";
            put(map(line_width, y));
            content_ << " l\n";
        }
    }
}

void PdfDevice::DrawTextA(const TextRequest& request) { DrawText(request); }

void PdfDevice::DrawText(const TextRequest& request) {
    if (request.text.empty()) return;
    ++element_count_;

    TextRequest text = request;
    text.text = MTextWrap::Apply(text);

    const bool has_codes = text.text.find('\\') != std::string::npos ||
                           text.text.find("%%") != std::string::npos;
    if (!has_codes) {
        content_ << "q\n";
        const std::uint32_t color = text.color == 0 ? default_ink_ : (text.color & 0xFFFFFFu);
        content_ << Rgb(color) << " RG\n0 w\n[] 0 d\n";
        EmitTextStrokes(text);
        content_ << "S\nQ\n";
        return;
    }
    const auto lines = MTextParser::Parse(text.text);
    if (lines.empty()) return;

    content_ << "q\n";
    const std::uint32_t color = text.color == 0 ? default_ink_ : (text.color & 0xFFFFFFu);
    content_ << Rgb(color) << " RG\n0 w\n[] 0 d\n";
    if (ShxRunsCovered(text, lines)) EmitShxRunStrokes(text, lines);
    else EmitFallbackRunStrokes(text, lines);
    content_ << "Q\n";
}

void PdfDevice::EmitShxRunStrokes(const TextRequest& text, const std::vector<MTextLine>& lines) {
    const auto anchor = transform_.Apply(text.anchor);
    const double h = transform_.ApplyLength(text.height > 0.0 ? text.height : 1.0);
    const double rot = -text.rotation;
    const double cs = std::cos(rot);
    const double sn = std::sin(rot);

    const auto block = ComputeBlockLayout(h, text.line_gap, text.vertical_align,
                                          static_cast<int>(lines.size()));
    const auto plans = PlanShxRunLines(lines, text, h, transform_.Scale(), dark_);
    std::uint32_t last_color = text.color == 0 ? default_ink_ : (text.color & 0xFFFFFFu);
    for (std::size_t li = 0; li < plans.size(); ++li) {
        const MTextLinePlan& plan = plans[li];
        double cursor = 0.0;
        if (text.horizontal_align == 1 || text.horizontal_align == 4) cursor = -plan.width * 0.5;
        else if (text.horizontal_align == 2) cursor = -plan.width;
        if (text.align_horizontal_to_ink) {

            detail::InkSpan span;
            double entry_x = 0.0;
            for (const auto& e : plan.entries) {
                for (const auto& glyph : ShxTextShapes::Glyphs(e.seg)) {
                    for (const auto& flat : glyph.strokes) {
                        for (std::size_t k = 0; k + 1 < flat.size(); k += 2)
                            detail::AddInkX(span, entry_x + flat[k]);
                    }
                }
                entry_x += e.advance;
            }
            cursor = detail::InkAlignCursor(span, text.horizontal_align, plan.width);
        }
        const double baseline_ly = block.LineBaseline(static_cast<int>(li));
        for (const auto& e : plan.entries) {
            const std::uint32_t color = e.color == 0 ? default_ink_ : (e.color & 0xFFFFFFu);
            if (color != last_color) {
                content_ << Rgb(color) << " RG\n";
                last_color = color;
            }
            auto put = [&](double ox, double ly_up) {
                const double oy = -ly_up;
                const dwg::core::Vec2 p{anchor.x + ox * cs - oy * sn,
                                        anchor.y + ox * sn + oy * cs};
                content_ << Number(p.x) << ' ' << Number(p.y);
            };
            for (const auto& flat : ShxTextShapes::Strokes(e.seg)) {
                const std::size_t n = flat.size() / 2;
                if (n < 2) continue;
                for (std::size_t k = 0; k < n; ++k) {
                    put(cursor + flat[2 * k], baseline_ly + e.raise + flat[2 * k + 1]);
                    content_ << (k == 0 ? " m\n" : " l\n");
                }
            }

            if (e.stack_bar_kind != 0 && e.advance > 0.0) {
                const double y0 = e.stack_bar_y - e.stack_bar_span;
                const double y1 = e.stack_bar_y + e.stack_bar_span;
                put(cursor, baseline_ly + y0);
                content_ << " m\n";
                put(cursor + e.advance, baseline_ly + y1);
                content_ << " l\n";
            }

            if (!e.is_stack && (e.underline || e.strike_through)) {
                const double y_up = e.underline ? -e.seg.cap_px * 0.15 : -e.seg.cap_px * 0.5;
                put(cursor, baseline_ly + y_up);
                content_ << " m\n";
                put(cursor + e.advance, baseline_ly + y_up);
                content_ << " l\n";
            }
            content_ << "S\n";
            cursor += e.advance;
        }
    }
}

void PdfDevice::EmitFallbackRunStrokes(const TextRequest& text,
                                       const std::vector<MTextLine>& lines) {

    const ShxTextBackend shx_backend(text.main_font, text.big_font, text.width_factor,
                                     text.oblique_angle);
    std::unique_ptr<TtfFallbackTextBackend> base_ttf;
    if (text.ttf_font != nullptr) {
        base_ttf =
            detail::MakeTtfFallbackBackend(text.ttf_font, text.ttf_cjk_font, text.width_factor,
                                           false, text.oblique_angle);
    }
    const TextBackend& backend =
        base_ttf != nullptr
            ? static_cast<const TextBackend&>(*base_ttf)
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
                if (auto owned = detail::MakeTtfFallbackBackend(pair.primary, pair.cjk, wf, false,
                                                                oblique)) {
                    return store(std::move(owned));
                }
            }
            run_font_cache.emplace(key, &backend);
            return &backend;
        }
        if (text.ttf_font != nullptr) {
            if (auto owned = detail::MakeTtfFallbackBackend(text.ttf_font, text.ttf_cjk_font, wf,
                                                            false, oblique)) {
                return store(std::move(owned));
            }
        } else if (text.main_font != nullptr || text.big_font != nullptr) {
            return store(std::make_unique<ShxTextBackend>(text.main_font, text.big_font, wf,
                                                          oblique));
        }
        run_font_cache.emplace(key, &backend);
        return &backend;
    };
    const auto anchor = transform_.Apply(text.anchor);
    const double h = transform_.ApplyLength(text.height > 0.0 ? text.height : 1.0);
    const double rot = -text.rotation;
    const double cs = std::cos(rot);
    const double sn = std::sin(rot);
    const auto block = ComputeBlockLayout(h, text.line_gap, text.vertical_align,
                                          static_cast<int>(lines.size()));
    const double world_to_px = transform_.Scale();
    std::uint32_t last_stroke_color = text.color == 0 ? default_ink_ : (text.color & 0xFFFFFFu);
    std::uint32_t last_fill_color = 0xFFFFFFFFu;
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

            detail::InkSpan span;
            double seg_x = 0.0;
            for (const auto& seg : segs) {
                const TextBackend& seg_backend = seg.backend != nullptr ? *seg.backend : backend;
                double glyph_x = seg_x;
                for (const char32_t cp : ShxTextShapes::DecodeUtf8(seg.text)) {
                    const GlyphOutline glyph = seg_backend.GetGlyph(cp, seg.cap);
                    detail::AddGlyphInk(span, glyph, glyph_x);
                    glyph_x += glyph.advance;
                }
                seg_x += seg.advance;
            }
            cursor = detail::InkAlignCursor(span, text.horizontal_align, line_width);
        }
        const double baseline_ly = block.LineBaseline(static_cast<int>(li));
        for (const auto& seg : segs) {
            const std::uint32_t color = seg.color == 0 ? default_ink_ : (seg.color & 0xFFFFFFu);
            const TextBackend& seg_backend = seg.backend != nullptr ? *seg.backend : backend;
            const bool seg_is_ttf = seg_backend.Name() == "TtfFallbackTextBackend" ||
                                    seg_backend.Name() == "TtfTextBackend";
            auto put = [&](double ox, double ly_up) {
                const double oy = -ly_up;
                const dwg::core::Vec2 p{anchor.x + ox * cs - oy * sn,
                                        anchor.y + ox * sn + oy * cs};
                content_ << Number(p.x) << ' ' << Number(p.y);
            };
            const double seg_start = cursor;
            const double seg_baseline = baseline_ly + seg.raise;
            const bool has_bar = seg.stack_bar_kind != 0 && seg.stack_bar_width > 0.0;
            if (seg_is_ttf) {

                bool any_contour = false;
                for (const char32_t cp : ShxTextShapes::DecodeUtf8(seg.text)) {
                    const GlyphOutline glyph = seg_backend.GetGlyph(cp, seg.cap);
                    for (const auto& pl : glyph.polylines) {
                        if (pl.size() < 3) continue;
                        if (!any_contour) {
                            if (color != last_fill_color) {
                                content_ << Rgb(color) << " rg\n";
                                last_fill_color = color;
                            }
                            any_contour = true;
                        }
                        put(cursor + pl[0].x, seg_baseline + pl[0].y);
                        content_ << " m\n";
                        for (std::size_t k = 1; k < pl.size(); ++k) {
                            put(cursor + pl[k].x, seg_baseline + pl[k].y);
                            content_ << " l\n";
                        }
                        content_ << "h\n";
                    }
                    cursor += glyph.advance;
                }
                if (any_contour) content_ << "f\n";

                if (has_bar || (!seg.is_stack && (seg.underline || seg.strike))) {
                    if (color != last_stroke_color) {
                        content_ << Rgb(color) << " RG\n";
                        last_stroke_color = color;
                    }
                    if (has_bar) {
                        const double y0 = seg_baseline + seg.stack_bar_y - seg.stack_bar_span;
                        const double y1 = seg_baseline + seg.stack_bar_y + seg.stack_bar_span;
                        put(seg_start, y0);
                        content_ << " m\n";
                        put(seg_start + seg.stack_bar_width, y1);
                        content_ << " l\n";
                    }
                    if (!seg.is_stack && (seg.underline || seg.strike)) {
                        const double y_up = seg.underline ? -seg.cap * 0.15 : -seg.cap * 0.5;
                        put(seg_start, seg_baseline + y_up);
                        content_ << " m\n";
                        put(seg_start + seg.advance, seg_baseline + y_up);
                        content_ << " l\n";
                    }
                    content_ << "S\n";
                }
            } else {
                if (color != last_stroke_color) {
                    content_ << Rgb(color) << " RG\n";
                    last_stroke_color = color;
                }
                for (const char32_t cp : ShxTextShapes::DecodeUtf8(seg.text)) {
                    const GlyphOutline glyph = seg_backend.GetGlyph(cp, seg.cap);
                    for (const auto& pl : glyph.polylines) {
                        if (pl.size() < 2) continue;
                        put(cursor + pl[0].x, seg_baseline + pl[0].y);
                        content_ << " m\n";
                        for (std::size_t k = 1; k < pl.size(); ++k) {
                            put(cursor + pl[k].x, seg_baseline + pl[k].y);
                            content_ << " l\n";
                        }
                    }
                    cursor += glyph.advance;
                }
                if (has_bar) {
                    const double y0 = seg_baseline + seg.stack_bar_y - seg.stack_bar_span;
                    const double y1 = seg_baseline + seg.stack_bar_y + seg.stack_bar_span;
                    put(seg_start, y0);
                    content_ << " m\n";
                    put(seg_start + seg.stack_bar_width, y1);
                    content_ << " l\n";
                }
                if (!seg.is_stack && (seg.underline || seg.strike)) {
                    const double y_up = seg.underline ? -seg.cap * 0.15 : -seg.cap * 0.5;
                    put(seg_start, seg_baseline + y_up);
                    content_ << " m\n";
                    put(seg_start + seg.advance, seg_baseline + y_up);
                    content_ << " l\n";
                }
                content_ << "S\n";
            }
            cursor = seg_start + seg.advance;
        }
    }
}

std::string PdfDevice::Result() const {
    std::string content = content_.str();
    if (!content.empty() && content.back() != '\n') content.push_back('\n');
    const double w = viewport_.output_width > 0.0 ? viewport_.output_width : 100.0;
    const double h = viewport_.output_height > 0.0 ? viewport_.output_height : 100.0;

    const int shading_count = static_cast<int>(shadings_.size());
    const int gs_count = static_cast<int>(ext_g_states_.size());
    const int first_shading_obj = 4;
    const int first_gs_obj = first_shading_obj + shading_count;
    const int content_obj = first_gs_obj + gs_count;
    const int total_objs = content_obj;

    std::ostringstream pdf;
    pdf << "%PDF-1.4\n";

    pdf << "%\xE2\xE3\xCF\xD3\n";
    std::vector<std::streamoff> offsets(static_cast<std::size_t>(total_objs) + 1, 0);
    auto begin_obj = [&pdf, &offsets](int n) {
        offsets[static_cast<std::size_t>(n)] = static_cast<std::streamoff>(pdf.tellp());
        pdf << n << " 0 obj\n";
    };

    begin_obj(1);
    pdf << "<< /Type /Catalog /Pages 2 0 R >>\nendobj\n";
    begin_obj(2);
    pdf << "<< /Type /Pages /Kids [3 0 R] /Count 1 >>\nendobj\n";
    begin_obj(3);
    pdf << "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 " << Number(w) << ' ' << Number(h)
        << "] /Resources <<";
    if (shading_count > 0) {
        pdf << " /Shading <<";
        for (int i = 0; i < shading_count; ++i) {
            pdf << " /Sh" << (i + 1) << ' ' << (first_shading_obj + i) << " 0 R";
        }
        pdf << " >>";
    }
    if (gs_count > 0) {
        pdf << " /ExtGState <<";
        for (int i = 0; i < gs_count; ++i) {
            pdf << " /G" << (i + 1) << ' ' << (first_gs_obj + i) << " 0 R";
        }
        pdf << " >>";
    }
    pdf << " >> /Contents " << content_obj << " 0 R >>\nendobj\n";

    std::vector<std::uint8_t> stream;
    bool compressed = false;
    if (compress_) {
        const auto* first = reinterpret_cast<const std::uint8_t*>(content.data());
        stream = CompressZlib(std::span<const std::uint8_t>(first, content.size()));
        compressed = !stream.empty();
    }
    if (!compressed) {
        const auto* first = reinterpret_cast<const std::uint8_t*>(content.data());
        stream.assign(first, first + content.size());
    }

    for (int i = 0; i < shading_count; ++i) {
        begin_obj(first_shading_obj + i);
        const auto& s = shadings_[static_cast<std::size_t>(i)];
        pdf << "<< /ShadingType 2 /ColorSpace /DeviceRGB /Coords ["
            << Number(s.coords[0]) << ' ' << Number(s.coords[1]) << ' '
            << Number(s.coords[2]) << ' ' << Number(s.coords[3])
            << "] /Function << /FunctionType 2 /Domain [" << Number(s.domain[0]) << ' '
            << Number(s.domain[1]) << "] /C0 [" << Number(s.c0[0]) << ' '
            << Number(s.c0[1]) << ' ' << Number(s.c0[2]) << "] /C1 ["
            << Number(s.c1[0]) << ' ' << Number(s.c1[1]) << ' ' << Number(s.c1[2])
            << "] /N 1 >> /Extend [true true] >>\nendobj\n";
    }

    for (int i = 0; i < gs_count; ++i) {
        begin_obj(first_gs_obj + i);
        pdf << "<< /Type /ExtGState /ca " << Number(ext_g_states_[static_cast<std::size_t>(i)])
            << " >>\nendobj\n";
    }

    begin_obj(content_obj);
    pdf << "<< /Length " << stream.size();
    if (compressed) pdf << " /Filter /FlateDecode";
    pdf << " >>\nstream\n";
    pdf.write(reinterpret_cast<const char*>(stream.data()),
              static_cast<std::streamsize>(stream.size()));
    pdf << "\nendstream\nendobj\n";

    const std::streamoff xref_start = static_cast<std::streamoff>(pdf.tellp());
    pdf << "xref\n0 " << (total_objs + 1) << "\n0000000000 65535 f \n";
    for (int n = 1; n <= total_objs; ++n) {
        char entry[32];
        std::snprintf(entry, sizeof(entry), "%010lld 00000 n \n",
                      static_cast<long long>(offsets[static_cast<std::size_t>(n)]));
        pdf << entry;
    }
    pdf << "trailer\n<< /Size " << (total_objs + 1) << " /Root 1 0 R >>\nstartxref\n"
        << xref_start << "\n%%EOF\n";
    return pdf.str();
}

}
