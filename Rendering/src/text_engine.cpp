#include "text_engine.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dwg/rendering/aci_palette.hpp"
#include "dwg/rendering/mtext_layout.hpp"
#include "dwg/rendering/mtext_parser.hpp"
#include "dwg/rendering/shx_text_shapes.hpp"
#include "dwg/rendering/style_ttf_fonts.hpp"
#include "dwg/rendering/text_layout.hpp"
#include "mtext_run_style.hpp"
#include "text_ink_span.hpp"

namespace dwg::rendering::detail {

LegacyTextBackend SelectLegacyTextBackend(const TextRequest& text,
                                          const TextBackend& default_backend) {
    LegacyTextBackend out;

    if (text.ttf_font != nullptr) {
        out.ttf = MakeTtfFallbackBackend(text.ttf_font, text.ttf_cjk_font, text.width_factor,
                                         false, text.oblique_angle);
        if (out.ttf != nullptr) {
            out.backend = out.ttf.get();
            return out;
        }
    }

    if (text.main_font != nullptr || text.big_font != nullptr) {
        out.shx = std::make_unique<ShxTextBackend>(text.main_font, text.big_font,
                                                   text.width_factor, text.oblique_angle);
        out.backend = out.shx.get();
        return out;
    }
    out.backend = &default_backend;
    return out;
}

LegacyTextPlan BuildLegacyTextPlan(const TextRequest& text, double height,
                                   const TextBackend& backend) {

    const TextLayout lay = LayoutText(text, height);
    LegacyTextPlan plan;
    plan.lines.reserve(lay.lines.size());
    for (std::size_t li = 0; li < lay.lines.size(); ++li) {
        LegacyTextLinePlan line;
        line.text = lay.lines[li];
        if (lay.BlankLine(li)) {

            line.blank = true;
            plan.lines.push_back(std::move(line));
            continue;
        }
        line.width = backend.MeasureWidth(line.text, height);
        line.cursor = LineCursor(text.horizontal_align, line.width);
        if (text.align_horizontal_to_ink) {

            line.cursor = InkAlignCursor(MeasureInkSpan(backend, line.text, height),
                                         text.horizontal_align, line.width);
        }

        line.baseline = ((text.generation_flags & 4) != 0) ? lay.Baseline(li) : -lay.Baseline(li);
        plan.lines.push_back(std::move(line));
    }
    return plan;
}

SvgLegacyShxPlan BuildSvgLegacyShxPlan(const TextRequest& text, double height) {
    SvgLegacyShxPlan plan;

    std::vector<std::string> lines;
    {
        const std::string flat = ShxTextShapes::SanitizeText(text.text);
        std::string line;
        for (const char ch : flat) {
            if (ch == '\n') { lines.push_back(line); line.clear(); }
            else line.push_back(ch);
        }
        lines.push_back(line);
    }

    for (const auto& line_text : lines) {
        bool blank = true;
        for (const char ch : line_text)
            if (ch != ' ' && ch != '\t') { blank = false; break; }
        if (blank) continue;
        if (!ShxTextShapes::Covers(text.main_font.get(), text.big_font.get(), line_text)) {
            return plan;
        }
    }

    const MTextBlockMetrics lay = ComputeBlockLayout(height, text.line_gap, text.vertical_align,
                                                     static_cast<int>(lines.size()));
    const double pitch = lay.pitch;
    const double base0 = lay.base0;
    const double wf = text.width_factor > 0.0 ? text.width_factor : 1.0;
    plan.lines.reserve(lines.size());
    for (std::size_t li = 0; li < lines.size(); ++li) {
        const std::string& line_text = lines[li];
        SvgLegacyShxLinePlan line;
        bool blank = true;
        for (const char ch : line_text)
            if (ch != ' ' && ch != '\t') { blank = false; break; }
        if (blank) {

            line.blank = true;
            plan.lines.push_back(std::move(line));
            continue;
        }
        ShxTextSeg seg;
        seg.text = line_text;
        seg.main_font = text.main_font.get();
        seg.big_font = text.big_font.get();
        seg.cap_px = height;
        seg.wf = wf;
        seg.oblique = text.oblique_angle;
        line.seg = std::move(seg);
        line.width = ShxTextShapes::Measure(line.seg);
        double cursor = 0.0;
        if (text.horizontal_align == 1 || text.horizontal_align == 4)
            cursor = -line.width * 0.5;
        else if (text.horizontal_align == 2)
            cursor = -line.width;
        if (text.align_horizontal_to_ink) {

            bool has_ink = false;
            double lo = 0.0, hi = 0.0;
            for (const auto& pts : ShxTextShapes::Strokes(line.seg)) {
                for (std::size_t k = 0; k + 1 < pts.size(); k += 2) {
                    const double x = pts[k];
                    if (!has_ink) { lo = hi = x; has_ink = true; }
                    else { lo = std::min(lo, x); hi = std::max(hi, x); }
                }
            }
            if (has_ink) {
                if (text.horizontal_align == 1 || text.horizontal_align == 4)
                    cursor = -(lo + hi) * 0.5;
                else if (text.horizontal_align == 2)
                    cursor = -hi;
                else
                    cursor = -lo;
            }
        }
        line.cursor = cursor;

        const double baseline_ly = base0 - static_cast<double>(li) * pitch;

        line.base_eff = ((text.generation_flags & 4) != 0) ? -baseline_ly : baseline_ly;
        plan.lines.push_back(std::move(line));
    }
    plan.shx_ok = true;
    return plan;
}

std::unique_ptr<TtfFallbackTextBackend> SvgTtfBackendForFamily(const std::string& family,
                                                               bool bold, bool italic,
                                                               int charset, double width_factor,
                                                               double oblique_angle) {

    auto pair = StyleTtfFonts::ResolveFamily(family, bold, italic, charset);
    if (pair.primary == nullptr) return nullptr;
    return MakeTtfFallbackBackend(pair.primary, pair.cjk, width_factor, true, oblique_angle);
}

bool MeasureSvgHostLineInk(const TextRequest& text, std::string_view line, double h_out,
                           double& width, double& dx) {

    std::unique_ptr<TtfFallbackTextBackend> ttf_owned;
    std::unique_ptr<ShxTextBackend> shx_owned;
    const TextBackend* backend = nullptr;
    const double wf = text.width_factor > 0.0 ? text.width_factor : 1.0;
    const double oblique = std::isfinite(text.oblique_angle) ? text.oblique_angle : 0.0;
    if (text.ttf_font != nullptr) {
        ttf_owned = MakeTtfFallbackBackend(text.ttf_font, text.ttf_cjk_font, wf, true, oblique);
        backend = ttf_owned.get();
    } else if (!text.font_family.empty()) {
        ttf_owned = SvgTtfBackendForFamily(text.font_family, false, false, -1, wf, oblique);
        backend = ttf_owned.get();
    } else if (text.main_font != nullptr || text.big_font != nullptr) {
        shx_owned = std::make_unique<ShxTextBackend>(text.main_font, text.big_font, wf, oblique);
        backend = shx_owned.get();
    }
    if (backend == nullptr) return false;
    double x = 0.0;
    InkSpan span;
    for (const char32_t cp : ShxTextShapes::DecodeUtf8(line)) {
        const GlyphOutline glyph = backend->GetGlyph(cp, h_out);
        AddGlyphInk(span, glyph, x);
        x += glyph.advance;
    }
    width = x;
    dx = InkAlignCursor(span, text.horizontal_align, x) - LineCursor(text.horizontal_align, x);
    return true;
}

SvgLegacyHostPlan BuildSvgLegacyHostPlan(const TextRequest& text, double h_multi,
                                         double h_single) {
    SvgLegacyHostPlan plan;

    plan.host_wf = text.width_factor > 0.0 ? text.width_factor : 1.0;
    plan.host_shear = std::isfinite(text.oblique_angle) ? std::tan(text.oblique_angle) : 0.0;
    plan.has_host_affine =
        std::fabs(plan.host_wf - 1.0) > 1e-12 || std::fabs(plan.host_shear) > 1e-12;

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
    plan.multi_line = rows.size() > 1;
    plan.rows.reserve(rows.size());
    if (plan.multi_line) {

        const double h = h_multi;
        const double em = h * ShxTextShapes::kEmFactor;
        const double pitch = ShxTextShapes::LinePitch(h, text.line_gap);
        const double total_h = ShxTextShapes::BlockHeight(pitch, em, static_cast<int>(rows.size()));
        const int v_align = text.vertical_align;
        const double base0 = v_align == 1 ? total_h - em
                           : v_align == 2 ? total_h * 0.5 - em
                           : v_align == 3 ? -em
                           : 0.0;
        plan.h = h;
        plan.pitch = pitch;
        plan.base0 = base0;
        for (const auto& row_text : rows) {
            SvgLegacyHostLinePlan line;
            line.text = row_text;
            if (text.align_horizontal_to_ink) {
                double width = 0.0;
                if (!MeasureSvgHostLineInk(text, row_text, h, width, line.dx)) line.dx = 0.0;
            }
            plan.rows.push_back(std::move(line));
        }
        return plan;
    }

    plan.h = h_single;
    SvgLegacyHostLinePlan line;
    line.text = rows.front();
    if (text.align_horizontal_to_ink) {
        double width = 0.0;
        if (!MeasureSvgHostLineInk(text, rows.front(), h_single, width, line.dx)) line.dx = 0.0;
    }
    plan.rows.push_back(std::move(line));
    return plan;
}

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

SvgShxRunLinePlan BuildSvgShxRunLinePlan(const TextRequest& text, const MTextLine& line, double h,
                                         double h_world, double pitch, double base0,
                                         std::size_t line_index) {
    SvgShxRunLinePlan out;
    const double wf_base = text.width_factor > 0.0 ? text.width_factor : 1.0;

    double line_width = 0.0;
    for (const auto& run : line.runs) {
        const double sc = StackScale(run, h_world);
        const double wf =
            run.has_width_factor && run.width_factor > 0.0 ? run.width_factor : wf_base;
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
            SvgShxRunEntry top_e;
            top_e.seg = top;
            top_e.raise = sc * h;
            top_e.advance = 0.0;
            SvgShxRunEntry bot_e;
            bot_e.seg = bot;
            bot_e.raise = 0.0;
            bot_e.advance = block;
            out.entries.push_back(top_e);
            out.entries.push_back(bot_e);
            line_width += block;
        } else if (run.IsStack() && (run.stack_kind == '/' || run.stack_kind == '#') &&
                   !run.stack_top.empty() && !run.stack_bottom.empty()) {

            const double cap = h * sc;
            ShxTextSeg top = make_seg(run.stack_top);
            ShxTextSeg bot = make_seg(run.stack_bottom);
            const double block =
                std::max(ShxTextShapes::Measure(top), ShxTextShapes::Measure(bot));
            SvgShxRunEntry top_e;
            top_e.seg = top;
            top_e.raise = 0.5 * cap;
            top_e.advance = 0.0;
            SvgShxRunEntry bot_e;
            bot_e.seg = bot;
            bot_e.raise = -0.5 * cap;
            bot_e.advance = block;
            SvgShxRunEntry bar_e;
            bar_e.raise = 0.0;
            bar_e.advance = block;
            bar_e.bar_kind = run.stack_kind;
            bar_e.bar_y = 0.5 * cap;
            bar_e.bar_span = run.stack_kind == '#' ? 0.6 * cap : 0.0;
            out.entries.push_back(top_e);
            out.entries.push_back(bot_e);
            out.entries.push_back(bar_e);
            line_width += block;
        } else {
            const std::string s = ComposedText(run);
            if (s.empty()) continue;
            ShxTextSeg seg = make_seg(s);
            const double w = ShxTextShapes::Measure(seg);
            SvgShxRunEntry e;
            e.seg = seg;
            e.raise = 0.0;
            e.advance = w;
            out.entries.push_back(e);
            line_width += w;
        }
    }
    double cursor = 0.0;
    if (text.horizontal_align == 1 || text.horizontal_align == 4)
        cursor = -line_width * 0.5;
    else if (text.horizontal_align == 2)
        cursor = -line_width;
    if (text.align_horizontal_to_ink) {

        bool has_ink = false;
        double lo = 0.0, hi = 0.0, entry_x = 0.0;
        for (const auto& entry : out.entries) {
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
            else if (text.horizontal_align == 2)
                cursor = -hi;
            else
                cursor = -lo;
        }
    }
    out.width = line_width;
    out.cursor = cursor;
    out.baseline_ly = base0 - static_cast<double>(line_index) * pitch;
    return out;
}

const TextBackend* FallbackRunBackendSet::Resolve(const TextRequest& text, const MTextRun& run) {

    if (run.font_spec.empty() && !run.has_width_factor && !run.has_oblique) return base;
    const double wf = RunWidthFactor(text, run);
    const double oblique = RunObliqueAngle(text, run);
    const auto fmt17g = [](double v) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.17g", v);
        return std::string(buf);
    };
    const std::string key = run.font_spec + (run.bold ? "|b1" : "|b0") +
                            (run.italic ? "|i1" : "|i0") +
                            "|c" + std::to_string(run.charset) +
                            "|w" + fmt17g(wf) +
                            "|q" + fmt17g(oblique);
    const auto cached = cache.find(key);
    if (cached != cache.end()) return cached->second;
    auto store = [&](std::unique_ptr<TextBackend> backend_owned) {
        owned.push_back(std::move(backend_owned));
        const TextBackend* ptr = owned.back().get();
        cache.emplace(key, ptr);
        return ptr;
    };
    if (!run.font_spec.empty() && MTextParser::IsNonShxRunFont(run.font_spec)) {
        auto pair = StyleTtfFonts::ResolveFamily(run.font_spec, run.bold, run.italic,
                                                 run.charset);
        if (pair.primary != nullptr) {
            if (auto ttf_owned = MakeTtfFallbackBackend(pair.primary, pair.cjk, wf, false,
                                                        oblique)) {
                return store(std::move(ttf_owned));
            }
        }
        cache.emplace(key, base);
        return base;
    }
    if (text.ttf_font != nullptr) {
        if (auto ttf_owned = MakeTtfFallbackBackend(text.ttf_font, text.ttf_cjk_font, wf, false,
                                                    oblique)) {
            return store(std::move(ttf_owned));
        }
    } else if (text.main_font != nullptr || text.big_font != nullptr) {
        return store(std::make_unique<ShxTextBackend>(text.main_font, text.big_font, wf,
                                                      oblique));
    }
    cache.emplace(key, base);
    return base;
}

FallbackTextPlan BuildFallbackTextPlan(const TextRequest& text, const std::vector<MTextLine>& lines,
                                       double h, double world_to_px, bool dark,
                                       const TextBackend& default_backend) {

    FallbackTextPlan plan;
    plan.backends.shx = std::make_unique<ShxTextBackend>(text.main_font, text.big_font,
                                                         text.width_factor, text.oblique_angle);
    if (text.ttf_font != nullptr) {
        plan.backends.ttf = MakeTtfFallbackBackend(text.ttf_font, text.ttf_cjk_font,
                                                   text.width_factor, false, text.oblique_angle);
    }
    plan.backends.base = plan.backends.ttf != nullptr
                             ? static_cast<const TextBackend*>(plan.backends.ttf.get())
                             : ((text.main_font != nullptr || text.big_font != nullptr)
                                    ? static_cast<const TextBackend*>(plan.backends.shx.get())
                                    : &default_backend);
    const MTextBlockMetrics block = ComputeBlockLayout(h, text.line_gap, text.vertical_align,
                                                       static_cast<int>(lines.size()));
    plan.lines.reserve(lines.size());
    for (std::size_t li = 0; li < lines.size(); ++li) {
        FallbackTextLinePlan line_plan;
        double line_width = 0.0;
        for (const auto& run : lines[li].runs) {
            const double cap = run.has_absolute_height ? run.absolute_height * world_to_px
                                                       : h * run.height_scale;
            const double run_cap = cap > 0.0 ? cap : h;
            const TextBackend* seg_backend = plan.backends.Resolve(text, run);
            const std::uint32_t color =
                run.has_aci
                    ? AdaptInkForBackground(AciRgb(static_cast<std::uint16_t>(run.aci)), dark)
                    : (text.color & 0xFFFFFFu);
            if (run.IsStack() && run.stack_kind == '^' && !run.stack_top.empty() &&
                !run.stack_bottom.empty()) {

                FallbackTextSeg top;
                top.text = run.stack_top;
                top.cap = run_cap;
                top.backend = seg_backend;
                top.color = color;
                top.raise = run_cap;
                top.advance = 0.0;
                top.is_stack = true;
                FallbackTextSeg bottom = top;
                bottom.text = run.stack_bottom;
                bottom.raise = 0.0;
                const double w_top = seg_backend->MeasureWidth(run.stack_top, run_cap);
                const double w_bot = seg_backend->MeasureWidth(run.stack_bottom, run_cap);
                bottom.advance = std::max(w_top, w_bot);
                line_width += bottom.advance;
                line_plan.segs.push_back(std::move(top));
                line_plan.segs.push_back(std::move(bottom));
                continue;
            }
            if (run.IsStack() && (run.stack_kind == '/' || run.stack_kind == '#') &&
                !run.stack_top.empty() && !run.stack_bottom.empty()) {

                FallbackTextSeg top;
                top.text = run.stack_top;
                top.cap = run_cap;
                top.backend = seg_backend;
                top.color = color;
                top.raise = 0.5 * run_cap;
                top.advance = 0.0;
                top.is_stack = true;
                FallbackTextSeg bottom = top;
                bottom.text = run.stack_bottom;
                bottom.raise = -0.5 * run_cap;
                const double w_top = seg_backend->MeasureWidth(run.stack_top, run_cap);
                const double w_bot = seg_backend->MeasureWidth(run.stack_bottom, run_cap);
                const double block_w = std::max(w_top, w_bot);
                bottom.advance = block_w;
                FallbackTextSeg bar = top;
                bar.text.clear();
                bar.raise = 0.0;
                bar.advance = 0.0;
                bar.stack_bar_kind = run.stack_kind;
                bar.stack_bar_y = 0.5 * run_cap;
                bar.stack_bar_span = run.stack_kind == '#' ? 0.6 * run_cap : 0.0;
                bar.stack_bar_width = block_w;
                line_width += block_w;
                line_plan.segs.push_back(std::move(top));
                line_plan.segs.push_back(std::move(bar));
                line_plan.segs.push_back(std::move(bottom));
                continue;
            }
            const std::string s =
                run.IsStack() ? run.stack_top + "/" + run.stack_bottom : run.text;
            if (s.empty()) continue;
            FallbackTextSeg seg;
            seg.text = s;
            seg.cap = run_cap;
            seg.backend = seg_backend;
            seg.advance = seg_backend->MeasureWidth(s, run_cap);
            seg.color = color;
            seg.underline = run.underline;
            seg.strike = run.strike_through;
            line_width += seg.advance;
            line_plan.segs.push_back(std::move(seg));
        }
        double cursor = 0.0;
        if (text.horizontal_align == 1 || text.horizontal_align == 4) cursor = -line_width * 0.5;
        else if (text.horizontal_align == 2) cursor = -line_width;
        if (text.align_horizontal_to_ink) {

            InkSpan span;
            double seg_x = 0.0;
            for (const auto& seg : line_plan.segs) {
                const TextBackend& ink_backend =
                    seg.backend != nullptr ? *seg.backend : *plan.backends.base;
                double glyph_x = seg_x;
                for (const char32_t cp : ShxTextShapes::DecodeUtf8(seg.text)) {
                    const GlyphOutline glyph = ink_backend.GetGlyph(cp, seg.cap);
                    AddGlyphInk(span, glyph, glyph_x);
                    glyph_x += glyph.advance;
                }
                seg_x += seg.advance;
            }
            cursor = InkAlignCursor(span, text.horizontal_align, line_width);
        }
        line_plan.width = line_width;
        line_plan.cursor = cursor;
        line_plan.baseline_ly = block.LineBaseline(static_cast<int>(li));
        plan.lines.push_back(std::move(line_plan));
    }
    return plan;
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

bool MeasureSvgRunInk(const TextRequest& text, const MTextRun& run, double run_h, double& x,
                      InkSpan& span) {

    const std::string s = run.IsStack() ? run.stack_top + "/" + run.stack_bottom : run.text;
    if (s.empty()) return true;
    const double wf = RunWidthFactor(text, run);
    const double oblique = RunObliqueAngle(text, run);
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
        ttf_owned = MakeTtfFallbackBackend(text.ttf_font, text.ttf_cjk_font, wf, true, oblique);
        backend = ttf_owned.get();
    } else if (!text.font_family.empty()) {
        ttf_owned = SvgTtfBackendForFamily(text.font_family, run.bold, run.italic, -1, wf, oblique);
        backend = ttf_owned.get();
    } else if (text.ttf_font != nullptr) {
        ttf_owned = MakeTtfFallbackBackend(text.ttf_font, text.ttf_cjk_font, wf, true, oblique);
        backend = ttf_owned.get();
    } else if (text.main_font != nullptr || text.big_font != nullptr) {
        shx_owned = std::make_unique<ShxTextBackend>(text.main_font, text.big_font, wf, oblique);
        backend = shx_owned.get();
    }
    if (backend == nullptr) return false;
    for (const char32_t cp : ShxTextShapes::DecodeUtf8(s)) {
        const GlyphOutline glyph = backend->GetGlyph(cp, run_h);
        AddGlyphInk(span, glyph, x);
        x += glyph.advance;
    }
    return true;
}

SvgMarkupPlan BuildSvgMarkupPlan(const TextRequest& text, const std::vector<MTextLine>& lines,
                                 double h_world, double h, double world_to_px, bool dark,
                                 std::uint32_t default_ink) {

    SvgMarkupPlan plan;
    bool has_stack = false;
    bool has_run_style = false;
    bool has_run_affine = false;
    for (const auto& line : lines) {
        for (const auto& run : line.runs) {
            if (run.IsStack()) has_stack = true;
            if (run.has_aci || !run.font_spec.empty()) has_run_style = true;
            const double wf = RunWidthFactor(text, run);
            const double oblique = RunObliqueAngle(text, run);
            const double shear = std::isfinite(oblique) ? std::tan(oblique) : 0.0;
            if (std::fabs(wf - 1.0) > 1e-12 || std::fabs(shear) > 1e-12)
                has_run_affine = true;
        }
    }

    const MTextBlockMetrics lay = ComputeBlockLayout(h, text.line_gap, text.vertical_align,
                                                     static_cast<int>(lines.size()));
    const double pitch = lay.pitch;
    const double base0 = lay.base0;

    auto measure_line_run = [&](const MTextRun& run, double& cursor, InkSpan& span) -> bool {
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
                                 ? world_to_px * run.absolute_height
                                 : h * run.height_scale;
        return MeasureSvgRunInk(text, run, run_h, cursor, span);
    };

    plan.lines.reserve(lines.size());
    for (std::size_t li = 0; li < lines.size(); ++li) {
        const auto& line_runs = lines[li].runs;
        SvgMarkupLinePlan line_plan;
        const double baseline = static_cast<double>(li) * pitch - base0;
        line_plan.baseline = baseline;
        bool line_affine = false;
        if (has_run_affine) {
            for (const auto& run : line_runs) {
                const double wf = RunWidthFactor(text, run);
                const double oblique = RunObliqueAngle(text, run);
                const double shear = std::isfinite(oblique) ? std::tan(oblique) : 0.0;
                if (std::fabs(wf - 1.0) > 1e-12 || std::fabs(shear) > 1e-12) {
                    line_affine = true;
                    break;
                }
            }
        }

        if (line_affine) {
            double cursor = 0.0;
            InkSpan span;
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
                        ? InkAlignCursor(span, text.horizontal_align, cursor)
                        : LineCursor(text.horizontal_align, cursor);
                auto emit_text = [&](const std::string& content, double x, double y,
                                     double font_size, const MTextRun& run, double wf,
                                     double shear) {
                    SvgMarkupEmit e;
                    e.text = content;
                    e.x = x;
                    e.y = y;
                    e.font_size = font_size;
                    e.wf = wf;
                    e.shear = shear;
                    if (!run.font_spec.empty()) e.family = run.font_spec;
                    else if (!text.font_family.empty()) e.family = text.font_family;
                    e.bold = run.bold;
                    e.italic = run.italic;
                    e.fill = run.has_aci
                                 ? AdaptInkForBackground(
                                       AciRgb(static_cast<std::uint16_t>(run.aci)), dark)
                                 : (text.color == 0 ? default_ink : text.color);
                    line_plan.emits.push_back(std::move(e));
                };
                double rx = line_start;
                for (std::size_t ri = 0; ri < line_runs.size(); ++ri) {
                    const auto& run = line_runs[ri];
                    const double adv = run_advance[ri];
                    const double wf = RunWidthFactor(text, run);
                    const double oblique = RunObliqueAngle(text, run);
                    const double shear = std::isfinite(oblique) ? std::tan(oblique) : 0.0;
                    if (run.IsStack()) {
                        if (IsCaretStack(run)) {
                            const double stack_fs = h * StackScale(run, h_world);
                            emit_text(run.stack_top, rx, baseline - stack_fs, stack_fs, run, wf,
                                      shear);
                            emit_text(run.stack_bottom, rx, baseline, stack_fs, run, wf, shear);
                        } else {
                            const std::string s = ComposedText(run);
                            if (!s.empty()) emit_text(s, rx, baseline, h, run, wf, shear);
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
                            ? world_to_px * run.absolute_height
                            : h * run.height_scale;
                    emit_text(run.text, rx, baseline, run_h, run, wf, shear);
                    rx += adv;
                }
                line_plan.affine = true;
                plan.lines.push_back(std::move(line_plan));
                continue;
            }
        }
        double dx = 0.0;
        if (text.align_horizontal_to_ink) {
            double x = 0.0;
            InkSpan span;
            bool ink_ok = true;
            for (const auto& run : line_runs) {
                if (!measure_line_run(run, x, span)) {
                    ink_ok = false;
                    break;
                }
            }
            if (ink_ok) {
                dx = InkAlignCursor(span, text.horizontal_align, x) -
                     LineCursor(text.horizontal_align, x);
            }
        }
        line_plan.dx = dx;
        if (!has_stack && (has_run_style || has_run_affine)) {

            for (const auto& run : lines[li].runs) {
                if (run.text.empty()) continue;
                SvgMarkupSpan sp;
                sp.text = run.text;
                sp.wrap = false;
                if (run.has_aci) {

                    sp.has_fill = true;
                    sp.fill = AdaptInkForBackground(
                        AciRgb(static_cast<std::uint16_t>(run.aci)), dark);
                    sp.wrap = true;
                }
                if (!run.font_spec.empty()) {
                    sp.family = run.font_spec;
                    sp.wrap = true;
                }
                if (run.bold) {
                    sp.bold = true;
                    sp.wrap = true;
                }
                if (run.italic) {
                    sp.italic = true;
                    sp.wrap = true;
                }
                if (run.has_absolute_height && run.absolute_height > 0.0) {
                    sp.has_font_size = true;
                    sp.font_size = world_to_px * run.absolute_height;
                    sp.wrap = true;
                } else if (std::abs(run.height_scale - 1.0) > 1e-9) {
                    sp.has_font_size = true;
                    sp.font_size = h * run.height_scale;
                    sp.wrap = true;
                }
                line_plan.spans.push_back(std::move(sp));
            }
        } else {

            double tail_dx = 0.0;
            bool tail_is_em = true;
            for (const auto& run : lines[li].runs) {
                const double sc = StackScale(run, h_world);
                if (!IsCaretStack(run)) {
                    const std::string s = ComposedText(run);
                    if (!s.empty()) {
                        SvgMarkupSpan sp;
                        sp.text = s;
                        if (tail_dx > 1e-6) {
                            sp.wrap = true;
                            sp.has_dx = true;
                            sp.dx = tail_dx;
                            sp.dx_is_em = tail_is_em;
                        } else {
                            sp.wrap = false;
                        }
                        line_plan.spans.push_back(std::move(sp));
                        tail_dx = 0.0;
                        tail_is_em = true;
                    }
                } else {
                    const double stack_fs = h * sc;

                    double lead_dx = tail_dx;
                    const bool lead_is_em = tail_is_em;
                    if (lead_is_em && stack_fs > 0.0 && h > 0.0) lead_dx *= h / stack_fs;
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
                        InkSpan span;
                        if (MeasureSvgRunInk(text, top, stack_fs, x_top, span) &&
                            MeasureSvgRunInk(text, bottom, stack_fs, x_bottom, span)) {
                            top_adv = x_top;
                            bottom_adv = x_bottom;
                            measured = true;
                        }
                    }
                    SvgMarkupSpan first;
                    first.text = run.stack_top;
                    first.wrap = true;
                    first.has_font_size = true;
                    first.font_size = stack_fs;
                    first.dy_em = -1;
                    if (lead_dx > 1e-6) {
                        first.has_dx = true;
                        first.dx = lead_dx;
                        first.dx_is_em = lead_is_em;
                    }
                    SvgMarkupSpan second;
                    second.text = run.stack_bottom;
                    second.wrap = true;
                    second.has_font_size = true;
                    second.font_size = stack_fs;
                    second.dy_em = 1;
                    second.has_dx = true;
                    if (measured) {
                        second.dx = -top_adv;
                        second.dx_is_em = false;
                        tail_dx = std::max(0.0, top_adv - bottom_adv);
                        tail_is_em = false;
                    } else {
                        const double w_top = EstAdvanceEm(run.stack_top);
                        const double w_bot = EstAdvanceEm(run.stack_bottom);
                        second.dx = -w_top;
                        second.dx_is_em = true;
                        tail_dx = std::max(0.0, (w_top - w_bot) * sc);
                        tail_is_em = true;
                    }
                    line_plan.spans.push_back(std::move(first));
                    line_plan.spans.push_back(std::move(second));
                }
            }
        }
        plan.lines.push_back(std::move(line_plan));
    }
    plan.h = h;
    plan.has_stack = has_stack;
    plan.has_run_style = has_run_style;
    plan.has_run_affine = has_run_affine;
    return plan;
}

}
