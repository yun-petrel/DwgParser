#include "dwg/rendering/color_hex.hpp"
#include "dwg/rendering/svg_device.hpp"

#include "dwg/rendering/arc_sweep.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <locale>
#include <memory>

#include "dwg/rendering/aci_palette.hpp"
#include "dwg/rendering/dash_sampler.hpp"
#include "dwg/rendering/mtext_layout.hpp"
#include "dwg/rendering/mtext_wrap.hpp"
#include "dwg/rendering/shx_text_shapes.hpp"
#include "dwg/rendering/style_shx_fonts.hpp"
#include "dwg/rendering/style_ttf_fonts.hpp"
#include "dwg/rendering/text_backend.hpp"
#include "text_ink_span.hpp"

namespace dwg::rendering {
namespace {

constexpr double kTwoPi = 6.283185307179586476925286766559;

}

std::string SvgDevice::Number(double v) const {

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

void SvgDevice::WriteStroke(const StrokeStyle& stroke, double path_len) {

    const std::uint32_t color =
        (stroke.by_layer || stroke.color == 0) ? default_ink_ : stroke.color;
    body_ << " stroke=\"" << ColorHex(color) << '"';

    const double w = stroke.width_px > 0
                         ? static_cast<double>(stroke.width_px)
                         : (stroke.width > 0.0 ? transform_.ApplyLength(stroke.width) : 1.0);
    body_ << " stroke-width=\"" << Number(w) << '"';

    if (!stroke.dash_pattern.empty()) {
        body_ << " stroke-dasharray=\"";
        for (std::size_t i = 0; i < stroke.dash_pattern.size(); ++i) {
            if (i > 0) body_ << ' ';
            body_ << Number(transform_.ApplyLength(std::abs(stroke.dash_pattern[i])));
        }
        body_ << '"';
        const double phi = DashSampler::CenteredPhase(stroke.dash_pattern, path_len);
        if (phi > 1e-9)
            body_ << " stroke-dashoffset=\"" << Number(transform_.ApplyLength(phi)) << '"';
    }
}

void SvgDevice::WriteFill(const FillStyle& fill) {
    if (fill.none) {
        body_ << " fill=\"none\"";
        return;
    }

    const double op = std::min(1.0, std::max(0.0, fill.opacity));
    if (fill.stop_count == 2) {
        body_ << " fill=\"" << RegisterGradient(fill) << '"';
        if (op < 1.0) body_ << " fill-opacity=\"" << Number(op) << '"';
        return;
    }
    body_ << " fill=\"" << ColorHex(fill.color) << '"';
    if (op < 1.0) body_ << " fill-opacity=\"" << Number(op) << '"';
}

std::string SvgDevice::RegisterGradient(const FillStyle& fill) {
    const std::string id = "hg" + std::to_string(++gradient_count_);
    const double rad = fill.gradient_angle * 3.14159265358979323846 / 180.0;
    const double dx = std::cos(rad);
    const double dy = -std::sin(rad);
    defs_ << "<linearGradient id=\"" << id << "\" gradientUnits=\"objectBoundingBox\""
          << " x1=\"" << Number(0.5 - dx / 2.0) << "\" y1=\"" << Number(0.5 - dy / 2.0)
          << "\" x2=\"" << Number(0.5 + dx / 2.0) << "\" y2=\"" << Number(0.5 + dy / 2.0)
          << "\">";
    for (int i = 0; i < 2; ++i) {
        const auto& s = fill.stops[i];
        const double off = std::min(1.0, std::max(0.0, s.shift));
        defs_ << "<stop offset=\"" << Number(off) << "\" stop-color=\"" << ColorHex(s.color)
              << "\"/>";
    }
    defs_ << "</linearGradient>\n";
    return "url(#" + id + ")";
}

void SvgDevice::BeginPass(const Viewport& viewport) {
    transform_ = ViewTransform::From(viewport);
    default_ink_ = dark_ ? 0xFFFFFFu : 0x000000u;
    ++pass_count_;

    const double w = viewport.output_width > 0.0 ? viewport.output_width : 100.0;
    const double h = viewport.output_height > 0.0 ? viewport.output_height : 100.0;
    body_ << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << Number(w) << "\" height=\""
          << Number(h) << "\" viewBox=\"0 0 " << Number(w) << ' ' << Number(h) << "\">\n";

    body_ << "<rect x=\"0\" y=\"0\" width=\"" << Number(w) << "\" height=\"" << Number(h)
          << "\" fill=\"" << (dark_ ? "#1e1e1e" : "white") << "\"/>\n";
    pass_open_ = true;
}

void SvgDevice::EndPass() {

    while (clip_depth_ > 0) PopClip();
    if (!defs_.str().empty()) {
        body_ << "<defs>\n" << defs_.str() << "</defs>\n";
        defs_.str("");
        defs_.clear();
        gradient_count_ = 0;
    }
    body_ << "</svg>\n";
    pass_open_ = false;
}

void SvgDevice::PushClipRect(const dwg::core::Vec2& corner_a, const dwg::core::Vec2& corner_b) {
    const double x = std::min(corner_a.x, corner_b.x);
    const double y = std::min(corner_a.y, corner_b.y);
    const double w = std::abs(corner_b.x - corner_a.x);
    const double h = std::abs(corner_b.y - corner_a.y);
    const auto p = transform_.Apply(dwg::core::Vec2{x, y + h});
    const int id = ++clip_count_;
    defs_ << "<clipPath id=\"dwgclip" << id << "\"><rect x=\"" << Number(p.x) << "\" y=\""
          << Number(p.y) << "\" width=\"" << Number(transform_.ApplyLength(w))
          << "\" height=\"" << Number(transform_.ApplyLength(h)) << "\"/></clipPath>\n";
    body_ << "<g clip-path=\"url(#dwgclip" << id << ")\">\n";
    ++clip_depth_;
}

void SvgDevice::PopClip() {
    if (clip_depth_ <= 0) return;
    body_ << "</g>\n";
    --clip_depth_;
}

void SvgDevice::DrawLine(const dwg::core::Vec2& a, const dwg::core::Vec2& b,
                         const StrokeStyle& stroke) {
    const auto pa = transform_.Apply(a);
    const auto pb = transform_.Apply(b);
    body_ << "<line x1=\"" << Number(pa.x) << "\" y1=\"" << Number(pa.y) << "\" x2=\""
          << Number(pb.x) << "\" y2=\"" << Number(pb.y) << '"';
    WriteStroke(stroke, std::hypot(b.x - a.x, b.y - a.y));
    body_ << "/>\n";
    ++element_count_;
}

void SvgDevice::DrawRect(const dwg::core::Vec2& corner_a, const dwg::core::Vec2& corner_b,
                         const StrokeStyle& stroke) {
    const double x = std::min(corner_a.x, corner_b.x);
    const double y = std::min(corner_a.y, corner_b.y);
    const double w = std::abs(corner_b.x - corner_a.x);
    const double h = std::abs(corner_b.y - corner_a.y);
    const auto p = transform_.Apply(dwg::core::Vec2{x, y + h});
    body_ << "<rect x=\"" << Number(p.x) << "\" y=\"" << Number(p.y) << "\" width=\""
          << Number(transform_.ApplyLength(w)) << "\" height=\"" << Number(transform_.ApplyLength(h))
          << '"';
    WriteStroke(stroke, 2.0 * (w + h));
    body_ << " fill=\"none\"/>\n";
    ++element_count_;
}

void SvgDevice::DrawArc(const dwg::core::Vec2& center, double radius, double start_angle,
                        double end_angle, const StrokeStyle& stroke) {

    if (radius <= 0.0) {
        ++element_count_;
        return;
    }

    const dwg::core::Vec2 start{center.x + radius * std::cos(start_angle),
                                center.y + radius * std::sin(start_angle)};
    const dwg::core::Vec2 end{center.x + radius * std::cos(end_angle),
                              center.y + radius * std::sin(end_angle)};
    const double sweep = SweepBetween(start_angle, end_angle);
    const int large_arc = sweep > 3.14159265358979323846 ? 1 : 0;

    const auto ps = transform_.Apply(start);
    const auto pe = transform_.Apply(end);
    const double r = transform_.ApplyLength(radius);

    body_ << "<path d=\"M " << Number(ps.x) << ' ' << Number(ps.y) << " A " << Number(r) << ' '
          << Number(r) << " 0 " << large_arc << " 0 " << Number(pe.x) << ' ' << Number(pe.y)
          << '"';
    WriteStroke(stroke, sweep * radius);
    body_ << " fill=\"none\"/>\n";
    ++element_count_;
}

void SvgDevice::DrawCircle(const dwg::core::Vec2& center, double radius, const StrokeStyle& stroke,
                           const FillStyle& fill) {
    const auto c = transform_.Apply(center);
    const double r = transform_.ApplyLength(radius);
    if (fill.none) {
        body_ << "<circle cx=\"" << Number(c.x) << "\" cy=\"" << Number(c.y) << "\" r=\""
              << Number(r) << '"';
        WriteStroke(stroke, kTwoPi * radius);
        body_ << " fill=\"none\"/>\n";
    } else {
        body_ << "<circle cx=\"" << Number(c.x) << "\" cy=\"" << Number(c.y) << "\" r=\""
              << Number(r) << '"';
        WriteFill(fill);

        if (fill.stroked) WriteStroke(stroke, kTwoPi * radius);
        body_ << "/>\n";
    }
    ++element_count_;
}

void SvgDevice::SetPointMarker(PointMarker marker) noexcept { point_marker_ = marker; }

void SvgDevice::DrawPointMarker(const dwg::core::Vec2& center, const StrokeStyle& stroke,
                                const FillStyle& fill, double radius_world) {
    const auto c = transform_.Apply(center);
    const std::uint32_t color = (stroke.by_layer || stroke.color == 0)
                                    ? default_ink_
                                    : (stroke.color & 0xFFFFFFu);
    const std::string hex = ColorHex(color);
    if (radius_world > 0.0) {
        const double arm = std::max(transform_.ApplyLength(radius_world), 0.5);
        auto line = [&](double x1, double y1, double x2, double y2) {
            body_ << "<line x1=\"" << Number(x1) << "\" y1=\"" << Number(y1) << "\" x2=\""
                  << Number(x2) << "\" y2=\"" << Number(y2) << "\" stroke=\"" << hex
                  << "\" stroke-width=\"1\"/>\n";
            ++element_count_;
        };
        auto dot = [&]() {
            body_ << "<rect x=\"" << Number(c.x - 0.5) << "\" y=\"" << Number(c.y - 0.5)
                  << "\" width=\"1\" height=\"1\" fill=\"" << hex << "\"/>\n";
            ++element_count_;
        };
        auto ring = [&]() {
            body_ << "<circle cx=\"" << Number(c.x) << "\" cy=\"" << Number(c.y) << "\" r=\""
                  << Number(arm) << "\" fill=\"none\" stroke=\"" << hex
                  << "\" stroke-width=\"1\"/>\n";
            ++element_count_;
        };
        auto square = [&]() {
            body_ << "<rect x=\"" << Number(c.x - arm) << "\" y=\"" << Number(c.y - arm)
                  << "\" width=\"" << Number(2 * arm) << "\" height=\"" << Number(2 * arm)
                  << "\" fill=\"none\" stroke=\"" << hex << "\" stroke-width=\"1\"/>\n";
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
        return;
    }
    const double arm = 3.0;
    auto line = [&](double x1, double y1, double x2, double y2) {
        body_ << "<line x1=\"" << Number(x1) << "\" y1=\"" << Number(y1) << "\" x2=\""
              << Number(x2) << "\" y2=\"" << Number(y2) << "\" stroke=\"" << hex
              << "\" stroke-width=\"1\"/>\n";
        ++element_count_;
    };
    auto dot_circle = [&]() {
        body_ << "<circle cx=\"" << Number(c.x) << "\" cy=\"" << Number(c.y) << "\" r=\""
              << Number(arm) << "\" fill=\"" << hex << "\"/>\n";
        ++element_count_;
    };
    auto cross = [&]() {
        line(c.x - arm, c.y, c.x + arm, c.y);
        line(c.x, c.y - arm, c.x, c.y + arm);
    };
    switch (point_marker_) {
        case PointMarker::kDot:
        case PointMarker::kBlank:
            break;
        case PointMarker::kCross: cross(); break;
        case PointMarker::kX:
            line(c.x - arm, c.y - arm, c.x + arm, c.y + arm);
            line(c.x - arm, c.y + arm, c.x + arm, c.y - arm);
            break;
        case PointMarker::kBar: line(c.x, c.y - arm, c.x, c.y + arm); break;
        case PointMarker::kCircle: dot_circle(); break;
        case PointMarker::kSquare:
            body_ << "<rect x=\"" << Number(c.x - arm) << "\" y=\"" << Number(c.y - arm)
                  << "\" width=\"" << Number(2 * arm) << "\" height=\"" << Number(2 * arm)
                  << "\" fill=\"" << hex << "\"/>\n";
            ++element_count_;
            break;
        case PointMarker::kDouble:
            dot_circle();
            cross();
            break;
        default:
            if (PointMarkerHasCircle(point_marker_)) dot_circle();
            if (PointMarkerHasSquare(point_marker_)) {
                body_ << "<rect x=\"" << Number(c.x - arm) << "\" y=\"" << Number(c.y - arm)
                      << "\" width=\"" << Number(2 * arm) << "\" height=\""
                      << Number(2 * arm) << "\" fill=\"" << hex << "\"/>\n";
                ++element_count_;
            }
            switch (PointMarkerInnerOf(point_marker_)) {
                case PointMarkerInner::kPlus: cross(); break;
                case PointMarkerInner::kX:
                    line(c.x - arm, c.y - arm, c.x + arm, c.y + arm);
                    line(c.x - arm, c.y + arm, c.x + arm, c.y - arm);
                    break;
                case PointMarkerInner::kBar:
                    line(c.x, c.y - arm, c.x, c.y + arm);
                    break;
                case PointMarkerInner::kDot:
                case PointMarkerInner::kBlank:
                default: break;
            }
            break;
    }
    (void)fill;
}

void SvgDevice::DrawPolyline(std::span<const dwg::core::Vec2> points, bool closed,
                             const StrokeStyle& stroke, const FillStyle& fill) {
    if (points.empty()) return;
    double path_len = 0.0;
    for (std::size_t i = 1; i < points.size(); ++i)
        path_len += std::hypot(points[i].x - points[i - 1].x, points[i].y - points[i - 1].y);
    if (closed && points.size() >= 2)
        path_len += std::hypot(points.front().x - points.back().x,
                               points.front().y - points.back().y);
    body_ << "<path d=\"M";
    for (std::size_t i = 0; i < points.size(); ++i) {
        const auto p = transform_.Apply(points[i]);
        body_ << (i == 0 ? " " : " L ") << Number(p.x) << ' ' << Number(p.y);
    }
    if (closed) body_ << " Z";
    body_ << '"';
    WriteStroke(stroke, path_len);
    WriteFill(fill);
    body_ << "/>\n";
    ++element_count_;
}

void SvgDevice::FillPolygon(std::span<const dwg::core::Vec2> ring, const FillStyle& fill) {
    if (ring.empty()) return;
    body_ << "<polygon points=\"";
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const auto p = transform_.Apply(ring[i]);
        if (i > 0) body_ << ' ';
        body_ << Number(p.x) << ',' << Number(p.y);
    }
    body_ << '"';

    if (fill.stroked && !fill.none) {
        body_ << " stroke=\"" << ColorHex(fill.color) << "\" stroke-width=\"1\""
              << " vector-effect=\"non-scaling-stroke\"";
    }
    WriteFill(fill);
    body_ << "/>\n";
    ++element_count_;
}

void SvgDevice::FillPolygonWithHoles(std::span<const std::vector<dwg::core::Vec2>> rings,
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

    body_ << "<path d=\"";
    bool first = true;
    for (const auto* ring : keep) {
        for (std::size_t i = 0; i < ring->size(); ++i) {
            const auto p = transform_.Apply((*ring)[i]);
            if (i == 0) body_ << (first ? "M " : " M ") << Number(p.x) << ' ' << Number(p.y);
            else body_ << " L " << Number(p.x) << ' ' << Number(p.y);
        }
        body_ << " Z";
        first = false;
    }
    body_ << '"';
    WriteFill(fill);
    body_ << " fill-rule=\"evenodd\"/>\n";
    ++element_count_;
}

void SvgDevice::DrawPath(std::span<const PathSeg> segs, bool closed, const StrokeStyle& stroke,
                         const FillStyle& fill) {
    if (segs.empty()) return;

    double path_len = 0.0;
    bool have_prev = false;
    dwg::core::Vec2 prev{};
    for (const auto& seg : segs) {
        switch (seg.kind) {
            case PathSeg::Kind::kMove:
                prev = seg.point;
                have_prev = true;
                break;
            case PathSeg::Kind::kLine:
                if (have_prev)
                    path_len += std::hypot(seg.point.x - prev.x, seg.point.y - prev.y);
                prev = seg.point;
                have_prev = true;
                break;
            case PathSeg::Kind::kArc: {
                const double sweep = SweepBetween(seg.start_angle, seg.end_angle);
                path_len += std::abs(sweep) * seg.radius;
                prev = dwg::core::Vec2{seg.point.x + seg.radius * std::cos(seg.end_angle),
                                       seg.point.y + seg.radius * std::sin(seg.end_angle)};
                have_prev = true;
                break;
            }
        }
    }
    if (closed && have_prev && !segs.empty() && segs.front().kind == PathSeg::Kind::kMove)
        path_len += std::hypot(prev.x - segs.front().point.x, prev.y - segs.front().point.y);
    body_ << "<path d=\"";
    bool first = true;
    dwg::core::Vec2 cursor{};
    for (const auto& seg : segs) {
        switch (seg.kind) {
            case PathSeg::Kind::kMove: {
                const auto p = transform_.Apply(seg.point);
                body_ << (first ? "M " : " M ") << Number(p.x) << ' ' << Number(p.y);
                cursor = p;
                break;
            }
            case PathSeg::Kind::kLine: {
                const auto p = transform_.Apply(seg.point);
                body_ << " L " << Number(p.x) << ' ' << Number(p.y);
                cursor = p;
                break;
            }
            case PathSeg::Kind::kArc: {
                const auto start = transform_.Apply(dwg::core::Vec2{
                    seg.point.x + seg.radius * std::cos(seg.start_angle),
                    seg.point.y + seg.radius * std::sin(seg.start_angle)});
                const auto end = transform_.Apply(dwg::core::Vec2{
                    seg.point.x + seg.radius * std::cos(seg.end_angle),
                    seg.point.y + seg.radius * std::sin(seg.end_angle)});
                const double sweep = SweepBetween(seg.start_angle, seg.end_angle);
                const int large_arc = sweep > 3.14159265358979323846 ? 1 : 0;
                const double r = transform_.ApplyLength(seg.radius);

                if (first || cursor != start)
                    body_ << (first ? "M " : " M ") << Number(start.x) << ' '
                          << Number(start.y);
                body_ << " A " << Number(r) << ' ' << Number(r) << " 0 " << large_arc << " 0 "
                      << Number(end.x) << ' ' << Number(end.y);
                cursor = end;
                break;
            }
        }
        first = false;
    }
    if (closed) body_ << " Z";
    body_ << '"';
    WriteStroke(stroke, path_len);
    WriteFill(fill);
    body_ << "/>\n";
    ++element_count_;
}

namespace {

double StackScale(const MTextRun& run, double h_world) {
    const double sc = run.has_absolute_height && h_world > 0.0
                          ? run.absolute_height / h_world
                          : run.height_scale;
    return sc > 0.0 ? sc : 1.0;
}

bool IsCaretStack(const MTextRun& run) {
    return run.IsStack() && run.stack_kind == '^' && !run.stack_top.empty() &&
           !run.stack_bottom.empty();
}

std::string ComposedText(const MTextRun& run) {
    if (!run.IsStack()) return run.text;
    return run.stack_top + "/" + run.stack_bottom;
}

void AppendXmlChar(std::string& out, char c) {
    const auto b = static_cast<unsigned char>(c);
    if ((b < 0x20 && b != 0x09 && b != 0x0A && b != 0x0D) || b == 0x7F) {
        out += "\xEF\xBF\xBD";
        return;
    }
    out.push_back(c);
}

void AppendEscaped(std::string& out, std::string_view text) {
    for (const char c : text) {
        switch (c) {
            case '&': out += "&" "amp;"; break;
            case '<': out += "&" "lt;"; break;
            case '>': out += "&" "gt;"; break;
            default: AppendXmlChar(out, c); break;
        }
    }
}

void AppendEscaped(std::ostream& out, std::string_view text) {
    std::string tmp;
    AppendEscaped(tmp, text);
    out << tmp;
}

void AppendEscapedAttr(std::string& out, std::string_view text) {
    for (const char c : text) {
        switch (c) {
            case '&': out += "&" "amp;"; break;
            case '<': out += "&" "lt;"; break;
            case '>': out += "&" "gt;"; break;
            case '"': out += "&" "quot;"; break;
            default: AppendXmlChar(out, c); break;
        }
    }
}

double EstAdvanceEm(std::string_view text) {
    double w = 0.0;
    for (const char32_t cp : ShxTextShapes::DecodeUtf8(text)) {
        const bool wide = (cp >= 0x1100 && cp <= 0x115F) || (cp >= 0x2E80 && cp <= 0x9FFF) ||
                          (cp >= 0xF900 && cp <= 0xFAFF) || (cp >= 0xFF00 && cp <= 0xFF60) ||
                          (cp >= 0x20000 && cp <= 0x3FFFD);
        w += wide ? 1.0 : 0.5;
    }
    return w;
}

std::unique_ptr<TtfFallbackTextBackend> SvgTtfBackendForFamily(const std::string& family,
                                                               bool bold, bool italic,
                                                               int charset,
                                                               double width_factor = 1.0,
                                                               double oblique_angle = 0.0) {
    auto pair = StyleTtfFonts::ResolveFamily(family, bold, italic, charset);
    if (pair.primary == nullptr) return nullptr;
    return detail::MakeTtfFallbackBackend(pair.primary, pair.cjk, width_factor, true,
                                          oblique_angle);
}

double SvgRunWidthFactor(const TextRequest& text, const MTextRun& run) {
    return run.has_width_factor && run.width_factor > 0.0
               ? run.width_factor
               : (text.width_factor > 0.0 ? text.width_factor : 1.0);
}

double SvgRunObliqueAngle(const TextRequest& text, const MTextRun& run) {
    return run.has_oblique && std::isfinite(run.oblique_rad)
               ? run.oblique_rad
               : (std::isfinite(text.oblique_angle) ? text.oblique_angle : 0.0);
}

bool MeasureSvgRunInk(const TextRequest& text, const MTextRun& run, double run_h,
                      double& x, detail::InkSpan& span) {
    const std::string s = run.IsStack() ? run.stack_top + "/" + run.stack_bottom : run.text;
    if (s.empty()) return true;
    const double wf = SvgRunWidthFactor(text, run);
    const double oblique = SvgRunObliqueAngle(text, run);
    std::unique_ptr<TtfFallbackTextBackend> ttf_owned;
    std::unique_ptr<ShxTextBackend> shx_owned;
    const TextBackend* backend = nullptr;
    if (!run.font_spec.empty() && MTextParser::IsNonShxRunFont(run.font_spec)) {
        ttf_owned = SvgTtfBackendForFamily(run.font_spec, run.bold, run.italic, run.charset, wf,
                                           oblique);
        backend = ttf_owned.get();
    } else if (!run.font_spec.empty()) {
        if (text.main_font != nullptr || text.big_font != nullptr) {
            shx_owned = std::make_unique<ShxTextBackend>(text.main_font, text.big_font, wf,
                                                         oblique);
            backend = shx_owned.get();
        }
    } else if (text.ttf_font != nullptr && !run.bold && !run.italic) {
        ttf_owned = detail::MakeTtfFallbackBackend(text.ttf_font, text.ttf_cjk_font, wf, true,
                                                   oblique);
        backend = ttf_owned.get();
    } else if (!text.font_family.empty()) {
        ttf_owned = SvgTtfBackendForFamily(text.font_family, run.bold, run.italic, -1, wf,
                                           oblique);
        backend = ttf_owned.get();
    } else if (text.ttf_font != nullptr) {
        ttf_owned = detail::MakeTtfFallbackBackend(text.ttf_font, text.ttf_cjk_font, wf, true,
                                                   oblique);
        backend = ttf_owned.get();
    } else if (text.main_font != nullptr || text.big_font != nullptr) {
        shx_owned = std::make_unique<ShxTextBackend>(text.main_font, text.big_font, wf,
                                                         oblique);
        backend = shx_owned.get();
    }
    if (backend == nullptr) return false;
    for (const char32_t cp : ShxTextShapes::DecodeUtf8(s)) {
        const GlyphOutline glyph = backend->GetGlyph(cp, run_h);
        detail::AddGlyphInk(span, glyph, x);
        x += glyph.advance;
    }
    return true;
}

bool MeasureSvgHostLineInk(const TextRequest& text, std::string_view line, double h_out,
                           double& width, double& dx) {
    std::unique_ptr<TtfFallbackTextBackend> ttf_owned;
    std::unique_ptr<ShxTextBackend> shx_owned;
    const TextBackend* backend = nullptr;
    const double wf = text.width_factor > 0.0 ? text.width_factor : 1.0;
    const double oblique =
        std::isfinite(text.oblique_angle) ? text.oblique_angle : 0.0;
    if (text.ttf_font != nullptr) {
        ttf_owned = detail::MakeTtfFallbackBackend(text.ttf_font, text.ttf_cjk_font, wf, true,
                                                   oblique);
        backend = ttf_owned.get();
    } else if (!text.font_family.empty()) {
        ttf_owned = SvgTtfBackendForFamily(text.font_family, false, false, -1, wf, oblique);
        backend = ttf_owned.get();
    } else if (text.main_font != nullptr || text.big_font != nullptr) {
        shx_owned = std::make_unique<ShxTextBackend>(text.main_font, text.big_font, wf,
                                                     oblique);
        backend = shx_owned.get();
    }
    if (backend == nullptr) return false;
    double x = 0.0;
    detail::InkSpan span;
    for (const char32_t cp : ShxTextShapes::DecodeUtf8(line)) {
        const GlyphOutline glyph = backend->GetGlyph(cp, h_out);
        detail::AddGlyphInk(span, glyph, x);
        x += glyph.advance;
    }
    width = x;
    dx = detail::InkAlignCursor(span, text.horizontal_align, x) -
         LineCursor(text.horizontal_align, x);
    return true;
}

}

void SvgDevice::DrawTextA(const TextRequest& request) { DrawText(request); }

void SvgDevice::DrawText(const TextRequest& request) {
    if (request.text.empty()) return;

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

    if (text.main_font == nullptr && text.big_font == nullptr)
        text.main_font = StyleShxFonts::FontFromShxRun(text.text);

    if ((text.main_font != nullptr || text.big_font != nullptr) &&
        !MTextParser::HasNonShxRunFont(text.text) && ShxCoversAllRuns(lines, text)) {
        DrawShxTextRuns(text, lines);
        return;
    }
    DrawTextMarkups(text, lines);
}

void SvgDevice::DrawTextLegacy(const TextRequest& text) {

    const bool text_mirror = text.mirrored_x || text.mirrored_y;
    auto mirror_conjugate = [&](const dwg::core::Vec2& a) {
        const double deg = text.rotation * 180.0 / 3.14159265358979323846;
        std::string s = "translate(" + Number(a.x) + "," + Number(a.y) + ")";
        if (text.rotation != 0.0) s += " rotate(" + Number(-deg) + ")";
        s += " scale(" + Number(text.mirrored_x ? -1.0 : 1.0) + "," +
             Number(text.mirrored_y ? -1.0 : 1.0) + ")";
        if (text.rotation != 0.0) s += " rotate(" + Number(deg) + ")";
        s += " translate(" + Number(-a.x) + "," + Number(-a.y) + ")";
        return s;
    };

    if ((text.main_font != nullptr || text.big_font != nullptr) &&
        !MTextParser::HasNonShxRunFont(text.text)) {
        const auto anchor = transform_.Apply(text.anchor);
        const double h = transform_.ApplyLength(text.height > 0.0 ? text.height : 1.0);
        const double wf = text.width_factor > 0.0 ? text.width_factor : 1.0;
        const double rot = text.rotation;
        const double cs = std::cos(rot);
        const double sn = std::sin(rot);
        const std::string hex = ColorHex(text.color == 0 ? default_ink_ : text.color);
        if (text_mirror)
            body_ << "<g transform=\"" << mirror_conjugate(anchor) << "\">\n";

        std::vector<std::string> lines;
        {
            const std::string flat = ShxTextShapes::SanitizeText(text.text);
            std::string line;
            for (const char c : flat) {
                if (c == '\n') { lines.push_back(line); line.clear(); }
                else line.push_back(c);
            }
            lines.push_back(line);
        }

        bool shx_ok = true;
        for (const auto& line : lines) {
            bool blank = true;
            for (const char c : line)
                if (c != ' ' && c != '\t') { blank = false; break; }
            if (blank) continue;
            if (!ShxTextShapes::Covers(text.main_font.get(), text.big_font.get(), line)) {
                shx_ok = false;
                break;
            }
        }
        if (shx_ok) {

        const std::size_t n_lines = lines.size();

        const auto lay = ComputeBlockLayout(h, text.line_gap, text.vertical_align,
                                            static_cast<int>(n_lines));
        const double pitch = lay.pitch;
        const double base0 = lay.base0;

        for (std::size_t li = 0; li < n_lines; ++li) {
            const std::string& line_text = lines[li];
            bool blank = true;
            for (const char c : line_text)
                if (c != ' ' && c != '\t') { blank = false; break; }
            if (blank) continue;
            ShxTextSeg seg;
            seg.text = line_text;
            seg.main_font = text.main_font.get();
            seg.big_font = text.big_font.get();
            seg.cap_px = h;
            seg.wf = wf;
            seg.oblique = text.oblique_angle;
            const double line_width = ShxTextShapes::Measure(seg);
            double cursor = 0.0;
            if (text.horizontal_align == 1 || text.horizontal_align == 4)
                cursor = -line_width * 0.5;
            else if (text.horizontal_align == 2) cursor = -line_width;
            if (text.align_horizontal_to_ink) {

                bool has_ink = false;
                double lo = 0.0, hi = 0.0;
                for (const auto& pts : ShxTextShapes::Strokes(seg)) {
                    for (std::size_t k = 0; k + 1 < pts.size(); k += 2) {
                        const double x = pts[k];
                        if (!has_ink) { lo = hi = x; has_ink = true; }
                        else { lo = std::min(lo, x); hi = std::max(hi, x); }
                    }
                }
                if (has_ink) {
                    if (text.horizontal_align == 1 || text.horizontal_align == 4)
                        cursor = -(lo + hi) * 0.5;
                    else if (text.horizontal_align == 2) cursor = -hi;
                    else cursor = -lo;
                }
            }

            const double baseline_ly = base0 - static_cast<double>(li) * pitch;
            for (const auto& pts : ShxTextShapes::Strokes(seg)) {
                const std::size_t n = pts.size() / 2;
                if (n < 2) continue;
                body_ << "<path d=\"";
                for (std::size_t k = 0; k < n; ++k) {

                    const double lx = cursor + pts[2 * k];
                    const double ly = baseline_ly + pts[2 * k + 1];
                    const double x = anchor.x + lx * cs - ly * sn;
                    const double y = anchor.y - (lx * sn + ly * cs);
                    body_ << (k == 0 ? 'M' : 'L') << Number(x) << ' ' << Number(y);
                    if (k + 1 < n) body_ << ' ';
                }

                body_ << "\" fill=\"none\" stroke=\"" << hex
                      << "\" stroke-width=\"1\"/>\n";
                ++element_count_;
            }
        }
        if (text_mirror) body_ << "</g>\n";
        return;
        }
    }
    const auto anchor = transform_.Apply(text.anchor);

    const double host_wf = text.width_factor > 0.0 ? text.width_factor : 1.0;
    const double host_shear =
        std::isfinite(text.oblique_angle) ? std::tan(text.oblique_angle) : 0.0;
    const bool has_host_affine =
        std::fabs(host_wf - 1.0) > 1e-12 || std::fabs(host_shear) > 1e-12;
    const auto append_host_affine = [&](double x, double y) {
        if (!has_host_affine) return;
        const double e = x * (1.0 - host_wf) + host_shear * y;
        body_ << " transform=\"matrix(" << Number(host_wf) << ",0," << Number(-host_shear)
              << ",1," << Number(e) << ",0)\"";
    };

    std::vector<std::string> rows;
    {
        std::string row;
        for (const char c : text.text) {
            if (c == '\n') { rows.push_back(std::move(row)); row.clear(); }
            else row.push_back(c);
        }
        rows.push_back(std::move(row));
    }
    for (auto& row : rows)
        if (!row.empty() && row.back() == '\r') row.pop_back();
    while (rows.size() > 1 && rows.back().empty()) rows.pop_back();
    if (rows.size() > 1) {

        const double h = transform_.ApplyLength(text.height > 0.0 ? text.height : 1.0);
        const double em = h * ShxTextShapes::kEmFactor;
        const double pitch = ShxTextShapes::LinePitch(h, text.line_gap);
        const double total_h =
            ShxTextShapes::BlockHeight(pitch, em, static_cast<int>(rows.size()));
        const int v_align = text.vertical_align;
        const double base0 = v_align == 1 ? total_h - em
                           : v_align == 2 ? total_h * 0.5 - em
                           : v_align == 3 ? -em
                           : 0.0;
        body_ << "<g transform=\"translate(" << Number(anchor.x) << ',' << Number(anchor.y)
              << ')';
        if (text.rotation != 0.0) {
            const double deg = text.rotation * 180.0 / 3.14159265358979323846;
            body_ << " rotate(" << Number(-deg) << ')';
        }
        if (text_mirror) {
            body_ << " scale(" << Number(text.mirrored_x ? -1.0 : 1.0) << ','
                  << Number(text.mirrored_y ? -1.0 : 1.0) << ')';
        }
        body_ << "\">\n";
        for (std::size_t li = 0; li < rows.size(); ++li) {
            double dx = 0.0;
            if (text.align_horizontal_to_ink) {
                double width = 0.0;
                if (!MeasureSvgHostLineInk(text, rows[li], h, width, dx)) dx = 0.0;
            }
            body_ << "<text x=\"" << Number(dx) << "\" y=\""
                  << Number(static_cast<double>(li) * pitch - base0) << '"';
            append_host_affine(dx, static_cast<double>(li) * pitch - base0);
            body_ << " font-size=\"" << Number(h) << '"';
            if (text.horizontal_align == 1 || text.horizontal_align == 4)
                body_ << " text-anchor=\"middle\"";
            if (text.horizontal_align == 2) body_ << " text-anchor=\"end\"";
            if (!text.font_family.empty()) {
                std::string attr;
                AppendEscapedAttr(attr, text.font_family);
                body_ << " font-family=\"" << attr << '"';
            }
            body_ << " fill=\"" << ColorHex(text.color == 0 ? default_ink_ : text.color)
                  << '"';
            body_ << '>';
            AppendEscaped(body_, rows[li]);
            body_ << "</text>\n";
            ++element_count_;
        }
        body_ << "</g>\n";
        return;
    }
    const double host_h = transform_.ApplyLength(text.height);
    double host_dx = 0.0;
    if (text.align_horizontal_to_ink) {
        double width = 0.0;
        if (!MeasureSvgHostLineInk(text, rows.front(), host_h, width, host_dx)) host_dx = 0.0;
    }
    if (text_mirror)
        body_ << "<g transform=\"" << mirror_conjugate(anchor) << "\">\n";
    body_ << "<text x=\"" << Number(anchor.x + host_dx) << "\" y=\"" << Number(anchor.y)
          << "\" font-size=\"" << Number(host_h) << '"';
    if (text.horizontal_align == 1) body_ << " text-anchor=\"middle\"";
    if (text.horizontal_align == 2) body_ << " text-anchor=\"end\"";
    if (!text.font_family.empty()) {
        std::string attr;
        AppendEscapedAttr(attr, text.font_family);
        body_ << " font-family=\"" << attr << '"';
    }

    body_ << " fill=\"" << ColorHex(text.color == 0 ? default_ink_ : text.color) << '"';
    if (text.rotation != 0.0 || has_host_affine) {
        body_ << " transform=\"";
        if (text.rotation != 0.0) {
            const double deg = text.rotation * 180.0 / 3.14159265358979323846;
            body_ << "rotate(" << Number(-deg) << ' ' << Number(anchor.x) << ' '
                  << Number(anchor.y) << ')';
            if (has_host_affine) body_ << ' ';
        }
        if (has_host_affine) {
            const double sx = anchor.x + host_dx;
            const double e = sx * (1.0 - host_wf) + host_shear * anchor.y;
            body_ << "matrix(" << Number(host_wf) << ",0," << Number(-host_shear) << ",1,"
                  << Number(e) << ",0)";
        }
        body_ << '"';
    }
    body_ << '>';

    AppendEscaped(body_, rows.front());
    body_ << "</text>\n";
    if (text_mirror) body_ << "</g>\n";
    ++element_count_;
}

bool SvgDevice::ShxCoversAllRuns(const std::vector<MTextLine>& lines,
                                  const TextRequest& text) const {
    for (const auto& line : lines) {
        std::string composed;
        for (const auto& run : line.runs) composed += ComposedText(run);

        if (composed.find_first_not_of(" \t\r\n") == std::string::npos) continue;
        if (!ShxTextShapes::Covers(text.main_font.get(), text.big_font.get(), composed))
            return false;
    }
    return true;
}

void SvgDevice::DrawShxTextRuns(const TextRequest& text,
                                const std::vector<MTextLine>& lines) {
    const auto anchor = transform_.Apply(text.anchor);
    const double h_world = text.height > 0.0 ? text.height : 1.0;
    const double h = transform_.ApplyLength(h_world);
    const double wf_base = text.width_factor > 0.0 ? text.width_factor : 1.0;
    const double rot = text.rotation;
    const double cs = std::cos(rot);
    const double sn = std::sin(rot);
    const std::string hex = ColorHex(text.color == 0 ? default_ink_ : text.color);
    const bool text_mirror = text.mirrored_x || text.mirrored_y;
    if (text_mirror) {
        const double deg = text.rotation * 180.0 / 3.14159265358979323846;
        body_ << "<g transform=\"translate(" << Number(anchor.x) << ',' << Number(anchor.y)
              << ')';
        if (text.rotation != 0.0) body_ << " rotate(" << Number(-deg) << ')';
        body_ << " scale(" << Number(text.mirrored_x ? -1.0 : 1.0) << ','
              << Number(text.mirrored_y ? -1.0 : 1.0) << ')';
        if (text.rotation != 0.0) body_ << " rotate(" << Number(deg) << ')';
        body_ << " translate(" << Number(-anchor.x) << ',' << Number(-anchor.y)
              << ")\">\n";
    }

    const auto lay = ComputeBlockLayout(h, text.line_gap, text.vertical_align,
                                        static_cast<int>(lines.size()));
    const double pitch = lay.pitch;
    const double base0 = lay.base0;

    struct Entry {
        ShxTextSeg seg;
        double raise;
        double advance;

        char bar_kind = 0;
        double bar_y = 0.0;
        double bar_span = 0.0;
    };
    for (std::size_t li = 0; li < lines.size(); ++li) {
        std::vector<Entry> plan;
        double line_width = 0.0;
        for (const auto& run : lines[li].runs) {
            const double sc = StackScale(run, h_world);
            const double wf = run.has_width_factor && run.width_factor > 0.0
                                  ? run.width_factor
                                  : wf_base;
            auto make_seg = [&](const std::string& s) {
                ShxTextSeg seg;
                seg.text = s;
                seg.main_font = text.main_font.get();
                seg.big_font = text.big_font.get();
                seg.cap_px = h * sc;
                seg.wf = wf;
                seg.oblique = run.has_oblique
                                  ? run.oblique_rad
                                  : (std::isfinite(text.oblique_angle) ? text.oblique_angle : 0.0);
                return seg;
            };
            if (IsCaretStack(run)) {

                ShxTextSeg top = make_seg(run.stack_top);
                ShxTextSeg bot = make_seg(run.stack_bottom);
                const double block =
                    std::max(ShxTextShapes::Measure(top), ShxTextShapes::Measure(bot));
                plan.push_back({top, sc * h, 0.0});
                plan.push_back({bot, 0.0, block});
                line_width += block;
            } else if (run.IsStack() && (run.stack_kind == '/' || run.stack_kind == '#') &&
                       !run.stack_top.empty() && !run.stack_bottom.empty()) {

                const double cap = h * sc;
                ShxTextSeg top = make_seg(run.stack_top);
                ShxTextSeg bot = make_seg(run.stack_bottom);
                const double block =
                    std::max(ShxTextShapes::Measure(top), ShxTextShapes::Measure(bot));
                Entry top_e{top, 0.5 * cap, 0.0};
                Entry bot_e{bot, -0.5 * cap, block};
                Entry bar_e{ShxTextSeg{}, 0.0, block};
                bar_e.bar_kind = run.stack_kind;
                bar_e.bar_y = 0.5 * cap;
                bar_e.bar_span = run.stack_kind == '#' ? 0.6 * cap : 0.0;
                plan.push_back(top_e);
                plan.push_back(bot_e);
                plan.push_back(bar_e);
                line_width += block;
            } else {
                const std::string s = ComposedText(run);
                if (s.empty()) continue;
                ShxTextSeg seg = make_seg(s);
                const double w = ShxTextShapes::Measure(seg);
                plan.push_back({seg, 0.0, w});
                line_width += w;
            }
        }
        double cursor = 0.0;
        if (text.horizontal_align == 1 || text.horizontal_align == 4)
            cursor = -line_width * 0.5;
        else if (text.horizontal_align == 2) cursor = -line_width;
        if (text.align_horizontal_to_ink) {

            bool has_ink = false;
            double lo = 0.0, hi = 0.0, entry_x = 0.0;
            for (const auto& entry : plan) {
                for (const auto& pts : ShxTextShapes::Strokes(entry.seg)) {
                    for (std::size_t k = 0; k + 1 < pts.size(); k += 2) {
                        const double x = entry_x + pts[k];
                        if (!has_ink) { lo = hi = x; has_ink = true; }
                        else { lo = std::min(lo, x); hi = std::max(hi, x); }
                    }
                }
                entry_x += entry.advance;
            }
            if (has_ink) {
                if (text.horizontal_align == 1 || text.horizontal_align == 4)
                    cursor = -(lo + hi) * 0.5;
                else if (text.horizontal_align == 2) cursor = -hi;
                else cursor = -lo;
            }
        }
        const double baseline_ly = base0 - static_cast<double>(li) * pitch;
        for (const auto& entry : plan) {
            for (const auto& pts : ShxTextShapes::Strokes(entry.seg)) {
                const std::size_t n = pts.size() / 2;
                if (n < 2) continue;
                body_ << "<path d=\"";
                for (std::size_t k = 0; k < n; ++k) {

                    const double lx = cursor + pts[2 * k];
                    const double ly = baseline_ly + entry.raise + pts[2 * k + 1];
                    const double x = anchor.x + lx * cs - ly * sn;
                    const double y = anchor.y - (lx * sn + ly * cs);
                    body_ << (k == 0 ? 'M' : 'L') << Number(x) << ' ' << Number(y);
                    if (k + 1 < n) body_ << ' ';
                }
                body_ << "\" fill=\"none\" stroke=\"" << hex
                      << "\" stroke-width=\"1\"/>\n";
                ++element_count_;
            }

            if (entry.bar_kind != 0 && entry.advance > 0.0) {
                const auto at = [&](double lx, double ly) {
                    const double x = anchor.x + lx * cs - ly * sn;
                    const double y = anchor.y - (lx * sn + ly * cs);
                    return std::pair<double, double>(x, y);
                };
                const auto p0 = at(cursor, baseline_ly + entry.bar_y - entry.bar_span);
                const auto p1 =
                    at(cursor + entry.advance, baseline_ly + entry.bar_y + entry.bar_span);
                body_ << "<path d=\"M" << Number(p0.first) << ' ' << Number(p0.second) << 'L'
                      << Number(p1.first) << ' ' << Number(p1.second)
                      << "\" fill=\"none\" stroke=\"" << hex << "\" stroke-width=\"1\"/>\n";
                ++element_count_;
            }
            cursor += entry.advance;
        }
    }
    if (text_mirror) body_ << "</g>\n";
}

void SvgDevice::DrawTextMarkups(const TextRequest& text,
                                const std::vector<MTextLine>& lines) {
    bool has_stack = false;
    bool has_run_style = false;
    bool has_run_affine = false;
    for (const auto& line : lines) {
        for (const auto& run : line.runs) {
            if (run.IsStack()) has_stack = true;
            if (run.has_aci || !run.font_spec.empty()) has_run_style = true;
            const double wf = SvgRunWidthFactor(text, run);
            const double oblique = SvgRunObliqueAngle(text, run);
            const double shear = std::isfinite(oblique) ? std::tan(oblique) : 0.0;
            if (std::fabs(wf - 1.0) > 1e-12 || std::fabs(shear) > 1e-12)
                has_run_affine = true;
        }
    }
    const double h_world = text.height > 0.0 ? text.height : 1.0;
    const double h = transform_.ApplyLength(h_world);
    const auto anchor = transform_.Apply(text.anchor);

    const auto lay = ComputeBlockLayout(h, text.line_gap, text.vertical_align,
                                        static_cast<int>(lines.size()));
    const double pitch = lay.pitch;
    const double base0 = lay.base0;

    body_ << "<g transform=\"translate(" << Number(anchor.x) << ',' << Number(anchor.y)
          << ')';
    if (text.rotation != 0.0) {
        const double deg = text.rotation * 180.0 / 3.14159265358979323846;
        body_ << " rotate(" << Number(-deg) << ')';
    }
    if (text.mirrored_x || text.mirrored_y) {
        body_ << " scale(" << Number(text.mirrored_x ? -1.0 : 1.0) << ','
              << Number(text.mirrored_y ? -1.0 : 1.0) << ')';
    }
    body_ << "\">\n";

    auto measure_line_run = [&](const MTextRun& run, double& cursor,
                                detail::InkSpan& span) -> bool {
        if (run.IsStack()) {
            if (IsCaretStack(run)) {
                const double stack_fs = h * StackScale(run, h_world);
                MTextRun top = run;
                top.stack_kind = 0;
                top.text = run.stack_top;
                MTextRun bottom = run;
                bottom.stack_kind = 0;
                bottom.text = run.stack_bottom;
                double x_top = cursor;
                double x_bottom = cursor;
                if (!MeasureSvgRunInk(text, top, stack_fs, x_top, span) ||
                    !MeasureSvgRunInk(text, bottom, stack_fs, x_bottom, span))
                    return false;
                cursor = std::max(x_top, x_bottom);
                return true;
            }
            MTextRun inline_run = run;
            inline_run.stack_kind = 0;
            inline_run.text = ComposedText(run);
            return MeasureSvgRunInk(text, inline_run, h, cursor, span);
        }
        const double run_h = run.has_absolute_height
                                 ? transform_.ApplyLength(run.absolute_height)
                                 : h * run.height_scale;
        return MeasureSvgRunInk(text, run, run_h, cursor, span);
    };

    for (std::size_t li = 0; li < lines.size(); ++li) {
        const auto& line_runs = lines[li].runs;
        const double baseline = static_cast<double>(li) * pitch - base0;
        bool line_affine = false;
        if (has_run_affine) {
            for (const auto& run : line_runs) {
                const double wf = SvgRunWidthFactor(text, run);
                const double oblique = SvgRunObliqueAngle(text, run);
                const double shear = std::isfinite(oblique) ? std::tan(oblique) : 0.0;
                if (std::fabs(wf - 1.0) > 1e-12 || std::fabs(shear) > 1e-12) {
                    line_affine = true;
                    break;
                }
            }
        }

        if (line_affine) {
            double cursor = 0.0;
            detail::InkSpan span;
            bool measure_ok = true;
            std::vector<double> run_advance;
            run_advance.reserve(line_runs.size());
            for (const auto& run : line_runs) {
                const double before = cursor;
                if (!measure_line_run(run, cursor, span)) {
                    measure_ok = false;
                    break;
                }
                run_advance.push_back(cursor - before);
            }
            if (measure_ok) {
                const double line_start =
                    text.align_horizontal_to_ink
                        ? detail::InkAlignCursor(span, text.horizontal_align, cursor)
                        : LineCursor(text.horizontal_align, cursor);
                auto emit_text = [&](const std::string& content, double x, double y,
                                     double font_size, const MTextRun& run, double wf,
                                     double shear) {
                    body_ << "<text x=\"" << Number(x) << "\" y=\"" << Number(y)
                          << "\" font-size=\"" << Number(font_size) << '"';
                    std::string family;
                    if (!run.font_spec.empty()) family = run.font_spec;
                    else if (!text.font_family.empty()) family = text.font_family;
                    if (!family.empty()) {
                        std::string attr;
                        AppendEscapedAttr(attr, family);
                        body_ << " font-family=\"" << attr << '"';
                    }
                    if (run.bold) body_ << " font-weight=\"bold\"";
                    if (run.italic) body_ << " font-style=\"italic\"";
                    const std::uint32_t fill =
                        run.has_aci
                            ? AdaptInkForBackground(
                                  AciRgb(static_cast<std::uint16_t>(run.aci)), dark_)
                            : (text.color == 0 ? default_ink_ : text.color);
                    body_ << " fill=\"" << ColorHex(fill) << '"';
                    if (std::fabs(wf - 1.0) > 1e-12 || std::fabs(shear) > 1e-12) {
                        const double e = x * (1.0 - wf) + shear * y;
                        body_ << " transform=\"matrix(" << Number(wf) << ",0,"
                              << Number(-shear) << ",1," << Number(e) << ",0)\"";
                    }
                    body_ << '>';
                    AppendEscaped(body_, content);
                    body_ << "</text>\n";
                    ++element_count_;
                };
                double rx = line_start;
                for (std::size_t ri = 0; ri < line_runs.size(); ++ri) {
                    const auto& run = line_runs[ri];
                    const double adv = run_advance[ri];
                    const double wf = SvgRunWidthFactor(text, run);
                    const double oblique = SvgRunObliqueAngle(text, run);
                    const double shear = std::isfinite(oblique) ? std::tan(oblique) : 0.0;
                    if (run.IsStack()) {
                        if (IsCaretStack(run)) {
                            const double stack_fs = h * StackScale(run, h_world);
                            emit_text(run.stack_top, rx, baseline - stack_fs, stack_fs, run,
                                      wf, shear);
                            emit_text(run.stack_bottom, rx, baseline, stack_fs, run, wf,
                                      shear);
                        } else {
                            const std::string s = ComposedText(run);
                            if (!s.empty())
                                emit_text(s, rx, baseline, h, run, wf, shear);
                        }
                        rx += adv;
                        continue;
                    }
                    if (run.text.empty()) {
                        rx += adv;
                        continue;
                    }
                    const double run_h =
                        run.has_absolute_height && run.absolute_height > 0.0
                            ? transform_.ApplyLength(run.absolute_height)
                            : h * run.height_scale;
                    emit_text(run.text, rx, baseline, run_h, run, wf, shear);
                    rx += adv;
                }
                continue;
            }
        }
        double dx = 0.0;
        if (text.align_horizontal_to_ink) {
            double x = 0.0;
            detail::InkSpan span;
            bool ink_ok = true;
            for (const auto& run : line_runs) {
                if (!measure_line_run(run, x, span)) {
                    ink_ok = false;
                    break;
                }
            }
            if (ink_ok) {
                dx = detail::InkAlignCursor(span, text.horizontal_align, x) -
                     LineCursor(text.horizontal_align, x);
            }
        }
        body_ << "<text x=\"" << Number(dx) << "\" y=\"" << Number(baseline)
              << "\" font-size=\"" << Number(h) << '"';
        if (text.horizontal_align == 1 || text.horizontal_align == 4)
            body_ << " text-anchor=\"middle\"";
        if (text.horizontal_align == 2) body_ << " text-anchor=\"end\"";
        if (!text.font_family.empty()) {
            std::string attr;
            AppendEscapedAttr(attr, text.font_family);
            body_ << " font-family=\"" << attr << '"';
        }
        body_ << " fill=\"" << ColorHex(text.color == 0 ? default_ink_ : text.color) << '"';
        body_ << '>';

        std::string markup;
        if (!has_stack && (has_run_style || has_run_affine)) {

            for (const auto& run : lines[li].runs) {
                if (run.text.empty()) continue;
                std::string attrs;
                if (run.has_aci) {

                    const std::uint32_t rgb = AdaptInkForBackground(
                        AciRgb(static_cast<std::uint16_t>(run.aci)), dark_);
                    attrs += " fill=\"" + ColorHex(rgb) + '"';
                }
                if (!run.font_spec.empty()) {
                    attrs += " font-family=\"";
                    AppendEscapedAttr(attrs, run.font_spec);
                    attrs += '"';
                }
                if (run.bold) attrs += " font-weight=\"bold\"";
                if (run.italic) attrs += " font-style=\"italic\"";
                if (run.has_absolute_height && run.absolute_height > 0.0) {
                    attrs += " font-size=\""
                             + Number(transform_.ApplyLength(run.absolute_height)) + '"';
                } else if (std::abs(run.height_scale - 1.0) > 1e-9) {
                    attrs += " font-size=\"" + Number(h * run.height_scale) + '"';
                }
                if (!attrs.empty()) {
                    markup += "<tspan" + attrs + ">";
                    AppendEscaped(markup, run.text);
                    markup += "</tspan>";
                } else {
                    AppendEscaped(markup, run.text);
                }
            }
        } else {

            double tail_dx = 0.0;
            bool tail_is_em = true;
            for (const auto& run : lines[li].runs) {
                const double sc = StackScale(run, h_world);
                if (!IsCaretStack(run)) {
                    const std::string s = ComposedText(run);
                    if (!s.empty()) {
                        if (tail_dx > 1e-6) {
                            markup += "<tspan dx=\"" + Number(tail_dx) +
                                      (tail_is_em ? "em" : "") + "\">";
                            AppendEscaped(markup, s);
                            markup += "</tspan>";
                        } else {
                            AppendEscaped(markup, s);
                        }
                        tail_dx = 0.0;
                        tail_is_em = true;
                    }
                } else {
                    const double stack_fs = h * sc;

                    double lead_dx = tail_dx;
                    const bool lead_is_em = tail_is_em;
                    if (lead_is_em && stack_fs > 0.0 && h > 0.0)
                        lead_dx *= h / stack_fs;
                    std::string lead_dx_attr;
                    if (lead_dx > 1e-6) {
                        lead_dx_attr = " dx=\"" + Number(lead_dx) +
                                       (lead_is_em ? "em" : "") + "\"";
                    }
                    double top_adv = 0.0;
                    double bottom_adv = 0.0;
                    bool measured = false;
                    {
                        MTextRun top = run;
                        top.stack_kind = 0;
                        top.text = run.stack_top;
                        MTextRun bottom = run;
                        bottom.stack_kind = 0;
                        bottom.text = run.stack_bottom;
                        double x_top = 0.0;
                        double x_bottom = 0.0;
                        detail::InkSpan span;
                        if (MeasureSvgRunInk(text, top, stack_fs, x_top, span) &&
                            MeasureSvgRunInk(text, bottom, stack_fs, x_bottom, span)) {
                            top_adv = x_top;
                            bottom_adv = x_bottom;
                            measured = true;
                        }
                    }
                    if (measured) {
                        markup += "<tspan font-size=\"" + Number(stack_fs) +
                                  "\" dy=\"-1em\"" + lead_dx_attr + ">";
                        AppendEscaped(markup, run.stack_top);
                        markup += "</tspan><tspan font-size=\"" + Number(stack_fs) +
                                  "\" dy=\"1em\" dx=\"-" + Number(top_adv) + "\">";
                        AppendEscaped(markup, run.stack_bottom);
                        markup += "</tspan>";
                        tail_dx = std::max(0.0, top_adv - bottom_adv);
                        tail_is_em = false;
                    } else {
                        const double w_top = EstAdvanceEm(run.stack_top);
                        const double w_bot = EstAdvanceEm(run.stack_bottom);
                        markup += "<tspan font-size=\"" + Number(stack_fs) +
                                  "\" dy=\"-1em\"" + lead_dx_attr + ">";
                        AppendEscaped(markup, run.stack_top);
                        markup += "</tspan><tspan font-size=\"" + Number(stack_fs) +
                                  "\" dy=\"1em\" dx=\"-" + Number(w_top) + "em\">";
                        AppendEscaped(markup, run.stack_bottom);
                        markup += "</tspan>";
                        tail_dx = std::max(0.0, (w_top - w_bot) * sc);
                        tail_is_em = true;
                    }
                }
            }
        }
        body_ << markup;
        body_ << "</text>\n";
        ++element_count_;
    }
    body_ << "</g>\n";
}

}
