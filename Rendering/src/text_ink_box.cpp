#include "dwg/rendering/text_ink_box.hpp"

#include <cmath>
#include <string>
#include <string_view>
#include <vector>

#include "dwg/rendering/mtext_layout.hpp"
#include "dwg/rendering/mtext_parser.hpp"
#include "dwg/rendering/mtext_wrap.hpp"
#include "dwg/rendering/shx_text_shapes.hpp"
#include "dwg/rendering/text_backend.hpp"
#include "dwg/rendering/text_layout.hpp"
#include "text_ink_span.hpp"

namespace dwg::rendering {
namespace {

using dwg::core::Box3;
using dwg::core::Vec3;

bool BlankLine(const std::string& s) noexcept {
    for (const char c : s) {
        if (c != ' ' && c != '\t') return false;
    }
    return true;
}

double EstimateLineWidth(std::string_view s, const double h) {
    double w = 0.0;
    for (const char32_t cp : ShxTextShapes::DecodeUtf8(s)) {
        const bool wide = (cp >= 0x1100 && cp <= 0x115F) || (cp >= 0x2E80 && cp <= 0x9FFF) ||
                          (cp >= 0xF900 && cp <= 0xFAFF) || (cp >= 0xFF00 && cp <= 0xFF60) ||
                          (cp >= 0x20000 && cp <= 0x3FFFD);
        w += wide ? 1.1 * h : 0.7 * h;
    }
    return w;
}

void AddLocalBox(Box3& box, const double cs, const double sn, const double ax, const double ay,
                 double x0, double x1, double y0, double y1, const bool mx = false,
                 const bool my = false) {
    if (mx) {
        std::swap(x0, x1);
        x0 = -x0;
        x1 = -x1;
    }
    if (my) {
        std::swap(y0, y1);
        y0 = -y0;
        y1 = -y1;
    }
    for (const double x : {x0, x1}) {
        for (const double y : {y0, y1}) {
            box.Add(Vec3{ax + x * cs - y * sn, ay + x * sn + y * cs, 0.0});
        }
    }
}

void AddStrokePoint(Box3& box, const double cs, const double sn, const double ax,
                    const double ay, double lx, double ly, const bool mx = false,
                    const bool my = false) {
    if (mx) lx = -lx;
    if (my) ly = -ly;
    box.Add(Vec3{ax + lx * cs - ly * sn, ay + lx * sn + ly * cs, 0.0});
}

void AddLocalBoxM(Box3& box, const double cs, const double sn, const double ax, const double ay,
                  double x0, double x1, double baseline, double y0, double y1,
                  const bool back, const bool flip) {
    if (back) {
        const double t = x0;
        x0 = -x1;
        x1 = -t;
    }
    if (flip) {
        const double t = y0;
        y0 = -y1;
        y1 = -t;
        baseline = -baseline;
    }
    AddLocalBox(box, cs, sn, ax, ay, x0, x1, baseline + y0, baseline + y1);
}

void AddStrokePointM(Box3& box, const double cs, const double sn, const double ax,
                     const double ay, double lx, double baseline, double gy,
                     const bool back, const bool flip) {
    if (back) lx = -lx;
    if (flip) {
        gy = -gy;
        baseline = -baseline;
    }
    AddStrokePoint(box, cs, sn, ax, ay, lx, baseline + gy);
}

}

Box3 TextInkBoxWorld(const TextRequest& req) {
    Box3 box;
    const double ax = req.anchor.x;
    const double ay = req.anchor.y;
    box.Add(Vec3{ax, ay, 0.0});
    if (req.text.empty()) return box;

    TextRequest text = req;
    text.text = MTextWrap::Apply(text);

    const double h = text.height > 0.0 ? text.height : 1.0;
    const double wf = text.width_factor > 0.0 ? text.width_factor : 1.0;
    const double rot = text.rotation;
    const double cs = std::cos(rot);
    const double sn = std::sin(rot);
    const double shear = std::isfinite(text.oblique_angle) ? std::tan(text.oblique_angle) : 0.0;

    const bool back = (text.generation_flags & 2) != 0 || text.mirrored_x;
    const bool flip = (text.generation_flags & 4) != 0 || text.mirrored_y;
    const bool has_codes = text.text.find('\\') != std::string::npos ||
                           text.text.find("%%") != std::string::npos;
    const bool has_fonts = text.main_font != nullptr || text.big_font != nullptr;

    const auto block_of = [&](const int line_count) {
        return ComputeBlockLayout(h, text.line_gap, static_cast<int>(text.vertical_align),
                                  line_count);
    };

    if (!has_codes) {

        std::vector<std::string> lines;
        {
            const std::string flat = ShxTextShapes::SanitizeText(text.text);
            std::string line;
            for (const char c : flat) {
                if (c == '\n') {
                    lines.push_back(line);
                    line.clear();
                } else {
                    line.push_back(c);
                }
            }
            lines.push_back(line);
        }

        bool shx = has_fonts && !MTextParser::HasNonShxRunFont(text.text);
        for (std::size_t li = 0; shx && li < lines.size(); ++li) {
            if (BlankLine(lines[li])) continue;
            if (!ShxTextShapes::Covers(text.main_font.get(), text.big_font.get(), lines[li]))
                shx = false;
        }
        if (shx) {

            const auto block = block_of(static_cast<int>(lines.size()));
            for (std::size_t li = 0; li < lines.size(); ++li) {
                if (BlankLine(lines[li])) continue;
                ShxTextSeg seg;
                seg.text = lines[li];
                seg.main_font = text.main_font.get();
                seg.big_font = text.big_font.get();
                seg.cap_px = h;
                seg.wf = wf;
                seg.oblique = text.oblique_angle;
                const double cursor =
                    LineCursor(text.horizontal_align, ShxTextShapes::Measure(seg));
                const double baseline = block.LineBaseline(static_cast<int>(li));
                for (const auto& pts : ShxTextShapes::Strokes(seg)) {
                    for (std::size_t k = 0; k + 1 < pts.size(); k += 2)
                        AddStrokePointM(box, cs, sn, ax, ay, cursor + pts[k], baseline,
                                        pts[k + 1], back, flip);
                }
            }
            return box;
        }

        if (text.ttf_font != nullptr) {
            auto backend = detail::MakeTtfFallbackBackend(
                text.ttf_font, text.ttf_cjk_font, wf, false, text.oblique_angle);
            if (backend != nullptr) {

                const TtfFont& primary = *text.ttf_font;
                const double em = h * detail::TtfCapEmFactor(primary, detail::TtfCapProbe(primary));
                const double upm = static_cast<double>(primary.units_per_em());
                double font_lo = upm > 0.0
                                     ? static_cast<double>(primary.DescenderUnits()) / upm * em
                                     : 0.0;
                double font_hi = upm > 0.0
                                     ? static_cast<double>(primary.AscenderUnits()) / upm * em
                                     : 0.0;
                const bool has_font_box = font_hi > font_lo;
                const TextLayout lay = LayoutText(text, h);
                for (std::size_t li = 0; li < lay.lines.size(); ++li) {
                    if (lay.BlankLine(li)) continue;
                    const std::string& ln = lay.lines[li];
                    const double line_width = backend->MeasureWidth(ln, h);
                    double cursor = LineCursor(text.horizontal_align, line_width);
                    if (text.align_horizontal_to_ink) {
                        cursor = detail::InkAlignCursor(
                            detail::MeasureInkSpan(*backend, ln, h), text.horizontal_align,
                            line_width);
                    }
                    const double start_cursor = cursor;
                    const double baseline = lay.Baseline(li);
                    if (has_font_box) {
                        double y0 = font_lo;
                        double y1 = font_hi;
                        if (text.underline) y0 = std::min(y0, -0.15 * h);
                        if (text.strike_through) y0 = std::min(y0, -0.5 * h);
                        const double sx0 = std::min(shear * y0, shear * y1);
                        const double sx1 = std::max(shear * y0, shear * y1);
                        AddLocalBoxM(box, cs, sn, ax, ay, cursor + sx0,
                                     cursor + line_width + sx1, baseline, y0, y1, back, flip);
                        continue;
                    }

                    for (const char32_t cp : ShxTextShapes::DecodeUtf8(ln)) {
                        const GlyphOutline glyph = backend->GetGlyph(cp, h);
                        for (const auto& pl : glyph.polylines)
                            for (const auto& p : pl)
                                AddStrokePointM(box, cs, sn, ax, ay, cursor + p.x, baseline,
                                                p.y, back, flip);
                        cursor += glyph.advance;
                    }
                    if (text.underline || text.strike_through) {
                        const double y = text.underline ? -0.15 * h : -0.5 * h;
                        const double l0 = back ? -start_cursor : start_cursor;
                        const double l1 = back ? -(start_cursor + line_width)
                                               : start_cursor + line_width;
                        AddLocalBoxM(box, cs, sn, ax, ay, l0, l1, baseline, y, y, false, flip);
                    }
                }
                return box;
            }
        }

        std::string one_line;
        for (const char c : text.text) {
            if (c != '\n' && c != '\r') one_line.push_back(c);
        }
        const double w = EstimateLineWidth(one_line, h) * wf;
        const double u0 = LineCursor(text.horizontal_align, w);
        const double y0 = -0.3 * h, y1 = h;
        const double sx0 = std::min(y0 * shear, y1 * shear);
        const double sx1 = std::max(y0 * shear, y1 * shear);
        AddLocalBoxM(box, cs, sn, ax, ay, u0 + sx0, u0 + w + sx1, 0.0, y0, y1, back, flip);
        return box;
    }

    const auto parsed = MTextParser::Parse(text.text);
    if (parsed.empty()) return box;
    const auto block = block_of(static_cast<int>(parsed.size()));
    if (has_fonts && ShxRunsCovered(text, parsed)) {

        const auto plans = PlanShxRunLines(parsed, text, h, 1.0);
        for (std::size_t li = 0; li < plans.size(); ++li) {
            const double x0 = LineCursor(text.horizontal_align, plans[li].width);
            const double baseline = block.LineBaseline(static_cast<int>(li));
            double cursor = x0;
            bool skirt = false;
            for (const auto& entry : plans[li].entries) {
                for (const auto& pts : ShxTextShapes::Strokes(entry.seg)) {
                    for (std::size_t k = 0; k + 1 < pts.size(); k += 2)
                        AddStrokePointM(box, cs, sn, ax, ay, cursor + pts[k], baseline,
                                        entry.raise + pts[k + 1], back, flip);
                }
                if (entry.underline || entry.strike_through) skirt = true;
                cursor += entry.advance;
            }
            if (skirt) AddLocalBoxM(box, cs, sn, ax, ay, x0, x0 + plans[li].width, baseline,
                                    -0.3 * h, -0.3 * h, back, flip);
        }
        return box;
    }

    for (std::size_t li = 0; li < parsed.size(); ++li) {
        std::string composed;
        bool stack = false;
        for (const auto& run : parsed[li].runs) {
            if (run.IsStack() && run.stack_kind == '^' && !run.stack_top.empty() &&
                !run.stack_bottom.empty())
                stack = true;
            composed += run.IsStack() ? run.stack_top + "/" + run.stack_bottom : run.text;
        }
        const double w = EstimateLineWidth(composed, h) * wf;
        const double cursor = LineCursor(text.horizontal_align, w);
        const double baseline = block.LineBaseline(static_cast<int>(li));
        const double y0 = baseline - 0.3 * h;
        const double y1 = baseline + (stack ? 2.0 * h : h);
        const double sx0 = std::min(y0 * shear, y1 * shear);
        const double sx1 = std::max(y0 * shear, y1 * shear);
        AddLocalBoxM(box, cs, sn, ax, ay, cursor + sx0, cursor + w + sx1, baseline,
                     y0 - baseline, y1 - baseline, back, flip);
    }
    return box;
}

}
