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
#include "text_engine.hpp"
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

}

void SvgDevice::DrawTextA(const TextRequest& request) { DrawText(request); }

void SvgDevice::DrawText(const TextRequest& request) {
    if (request.text.empty()) return;

    TextRequest text = request;
    text.text = MTextWrap::Apply(text);

    if (text.mirrored_x) text.generation_flags |= 2;
    if (text.mirrored_y) text.generation_flags |= 4;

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

    if ((text.main_font != nullptr || text.big_font != nullptr) &&
        !MTextParser::HasNonShxRunFont(text.text)) {
        const double h = transform_.ApplyLength(text.height > 0.0 ? text.height : 1.0);
        const detail::SvgLegacyShxPlan plan = detail::BuildSvgLegacyShxPlan(text, h);
        if (plan.shx_ok) {
            const auto anchor = transform_.Apply(text.anchor);
            const double rot = text.rotation;
            const double cs = std::cos(rot);
            const double sn = std::sin(rot);
            const std::string hex = ColorHex(text.color == 0 ? default_ink_ : text.color);

            for (const auto& line : plan.lines) {
                if (line.blank) continue;
                const double cursor = line.cursor;
                const double base_eff = line.base_eff;
                for (const auto& pts : ShxTextShapes::Strokes(line.seg)) {
                    const std::size_t n = pts.size() / 2;
                    if (n < 2) continue;
                    body_ << "<path d=\"";
                    for (std::size_t k = 0; k < n; ++k) {

                        double lx = cursor + pts[2 * k];
                        double gy = pts[2 * k + 1];
                        detail::MirrorByGenerationFlags(lx, gy, text.generation_flags);
                        const double ly = base_eff + gy;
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
            return;
        }
    }
    const auto anchor = transform_.Apply(text.anchor);

    const double h_multi = transform_.ApplyLength(text.height > 0.0 ? text.height : 1.0);
    const double h_single = transform_.ApplyLength(text.height);
    const auto host_plan = detail::BuildSvgLegacyHostPlan(text, h_multi, h_single);

    const double host_wf = host_plan.host_wf;
    const double host_shear = host_plan.host_shear;
    const bool has_host_affine = host_plan.has_host_affine;
    const auto append_host_affine = [&](double x, double y) {
        if (!has_host_affine) return;
        const double e = x * (1.0 - host_wf) + host_shear * y;
        body_ << " transform=\"matrix(" << Number(host_wf) << ",0," << Number(-host_shear)
              << ",1," << Number(e) << ",0)\"";
    };
    if (host_plan.multi_line) {

        const double h = host_plan.h;
        const double pitch = host_plan.pitch;
        const double base0 = host_plan.base0;
        body_ << "<g transform=\"translate(" << Number(anchor.x) << ',' << Number(anchor.y)
              << ')';
        if (text.rotation != 0.0) {
            const double deg = text.rotation * 180.0 / 3.14159265358979323846;
            body_ << " rotate(" << Number(-deg) << ')';
        }

        if ((text.generation_flags & 6) != 0) {
            body_ << " scale(" << ((text.generation_flags & 2) != 0 ? -1 : 1) << ','
                  << ((text.generation_flags & 4) != 0 ? -1 : 1) << ')';
        }
        body_ << "\">\n";
        for (std::size_t li = 0; li < host_plan.rows.size(); ++li) {
            const double dx = host_plan.rows[li].dx;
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
            AppendEscaped(body_, host_plan.rows[li].text);
            body_ << "</text>\n";
            ++element_count_;
        }
        body_ << "</g>\n";
        return;
    }
    const double host_h = host_plan.h;
    const double host_dx = host_plan.rows.front().dx;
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

    const bool gen_mx = (text.generation_flags & 2) != 0;
    const bool gen_my = (text.generation_flags & 4) != 0;
    if (text.rotation != 0.0 || has_host_affine || gen_mx || gen_my) {
        body_ << " transform=\"";
        bool need_space = false;
        if (gen_mx || gen_my) {
            const double sx = anchor.x * (1.0 - (gen_mx ? -1.0 : 1.0));
            const double sy = anchor.y * (1.0 - (gen_my ? -1.0 : 1.0));
            body_ << "translate(" << Number(sx) << ',' << Number(sy) << ") scale("
                  << (gen_mx ? -1 : 1) << ',' << (gen_my ? -1 : 1) << ')';
            need_space = true;
        }
        if (text.rotation != 0.0) {
            const double deg = text.rotation * 180.0 / 3.14159265358979323846;
            if (need_space) body_ << ' ';
            body_ << "rotate(" << Number(-deg) << ' ' << Number(anchor.x) << ' '
                  << Number(anchor.y) << ')';
            need_space = true;
        }
        if (has_host_affine) {
            if (need_space) body_ << ' ';
            const double sx = anchor.x + host_dx;
            const double e = sx * (1.0 - host_wf) + host_shear * anchor.y;
            body_ << "matrix(" << Number(host_wf) << ",0," << Number(-host_shear) << ",1,"
                  << Number(e) << ",0)";
        }
        body_ << '"';
    }
    body_ << '>';

    AppendEscaped(body_, host_plan.rows.front().text);
    body_ << "</text>\n";
    ++element_count_;
}

bool SvgDevice::ShxCoversAllRuns(const std::vector<MTextLine>& lines,
                                  const TextRequest& text) const {
    for (const auto& line : lines) {
        std::string composed;
        for (const auto& run : line.runs) composed += detail::ComposedText(run);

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
    const double rot = text.rotation;
    const double cs = std::cos(rot);
    const double sn = std::sin(rot);
    const std::string hex = ColorHex(text.color == 0 ? default_ink_ : text.color);

    const auto lay = ComputeBlockLayout(h, text.line_gap, text.vertical_align,
                                        static_cast<int>(lines.size()));
    const double pitch = lay.pitch;
    const double base0 = lay.base0;

    for (std::size_t li = 0; li < lines.size(); ++li) {
        const detail::SvgShxRunLinePlan line_plan =
            detail::BuildSvgShxRunLinePlan(text, lines[li], h, h_world, pitch, base0, li);
        double cursor = line_plan.cursor;
        const double baseline_ly = line_plan.baseline_ly;
        for (const auto& entry : line_plan.entries) {
            for (const auto& pts : ShxTextShapes::Strokes(entry.seg)) {
                const std::size_t n = pts.size() / 2;
                if (n < 2) continue;
                body_ << "<path d=\"";
                for (std::size_t k = 0; k < n; ++k) {

                    double lx = cursor + pts[2 * k];
                    double ly = baseline_ly + entry.raise + pts[2 * k + 1];

                    detail::MirrorByGenerationFlags(lx, ly, text.generation_flags);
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

                    detail::MirrorByGenerationFlags(lx, ly, text.generation_flags);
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
}

void SvgDevice::DrawTextMarkups(const TextRequest& text,
                                const std::vector<MTextLine>& lines) {
    const double h_world = text.height > 0.0 ? text.height : 1.0;
    const double h = transform_.ApplyLength(h_world);
    const auto anchor = transform_.Apply(text.anchor);

    const auto plan = detail::BuildSvgMarkupPlan(text, lines, h_world, h, transform_.Scale(),
                                                 dark_, default_ink_);

    body_ << "<g transform=\"translate(" << Number(anchor.x) << ',' << Number(anchor.y)
          << ')';
    if (text.rotation != 0.0) {
        const double deg = text.rotation * 180.0 / 3.14159265358979323846;
        body_ << " rotate(" << Number(-deg) << ')';
    }

    const bool gen_mx = (text.generation_flags & 2) != 0;
    const bool gen_my = (text.generation_flags & 4) != 0;
    if (gen_mx || gen_my) {
        body_ << " scale(" << (gen_mx ? -1 : 1) << ',' << (gen_my ? -1 : 1) << ')';
    }
    body_ << "\">\n";

    for (const auto& lp : plan.lines) {
        if (lp.affine) {

            for (const auto& e : lp.emits) {
                body_ << "<text x=\"" << Number(e.x) << "\" y=\"" << Number(e.y)
                      << "\" font-size=\"" << Number(e.font_size) << '"';
                if (!e.family.empty()) {
                    std::string attr;
                    AppendEscapedAttr(attr, e.family);
                    body_ << " font-family=\"" << attr << '"';
                }
                if (e.bold) body_ << " font-weight=\"bold\"";
                if (e.italic) body_ << " font-style=\"italic\"";
                body_ << " fill=\"" << ColorHex(e.fill) << '"';
                if (std::fabs(e.wf - 1.0) > 1e-12 || std::fabs(e.shear) > 1e-12) {
                    const double ex = e.x * (1.0 - e.wf) + e.shear * e.y;
                    body_ << " transform=\"matrix(" << Number(e.wf) << ",0," << Number(-e.shear)
                          << ",1," << Number(ex) << ",0)\"";
                }
                body_ << '>';
                AppendEscaped(body_, e.text);
                body_ << "</text>\n";
                ++element_count_;
            }
            continue;
        }

        body_ << "<text x=\"" << Number(lp.dx) << "\" y=\"" << Number(lp.baseline)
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

        for (const auto& sp : lp.spans) {
            if (!sp.wrap) {
                AppendEscaped(body_, sp.text);
                continue;
            }
            body_ << "<tspan";
            if (sp.has_fill) body_ << " fill=\"" << ColorHex(sp.fill) << '"';
            if (!sp.family.empty()) {
                std::string attr;
                AppendEscapedAttr(attr, sp.family);
                body_ << " font-family=\"" << attr << '"';
            }
            if (sp.bold) body_ << " font-weight=\"bold\"";
            if (sp.italic) body_ << " font-style=\"italic\"";
            if (sp.has_font_size) body_ << " font-size=\"" << Number(sp.font_size) << '"';
            if (sp.dy_em < 0) body_ << " dy=\"-1em\"";
            else if (sp.dy_em > 0) body_ << " dy=\"1em\"";
            if (sp.has_dx) {
                body_ << " dx=\"" << Number(sp.dx);
                if (sp.dx_is_em) body_ << "em";
                body_ << '"';
            }
            body_ << '>';
            AppendEscaped(body_, sp.text);
            body_ << "</tspan>";
        }
        body_ << "</text>\n";
        ++element_count_;
    }
    body_ << "</g>\n";
}

}
