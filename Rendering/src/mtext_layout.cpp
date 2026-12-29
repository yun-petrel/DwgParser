#include "dwg/rendering/mtext_layout.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

#include "dwg/rendering/aci_palette.hpp"
#include "dwg/rendering/shx_font.hpp"

namespace dwg::rendering {
namespace {

bool IsShxFileName(const std::string& name) {
    if (name.size() < 4) return false;
    const std::string_view tail(name.data() + name.size() - 4, 4);
    auto eq_ci = [](char a, char b) {
        return std::tolower(static_cast<unsigned char>(a)) ==
               std::tolower(static_cast<unsigned char>(b));
    };
    return std::equal(tail.begin(), tail.end(), std::string_view(".shx").begin(), eq_ci);
}

std::string ComposedText(const MTextRun& run) {
    if (!run.IsStack()) return run.text;
    return run.stack_top + "/" + run.stack_bottom;
}

}

MTextBlockMetrics ComputeBlockLayout(const double h_output, const double line_gap_factor,
                                     const int v_align, const int line_count) {
    MTextBlockMetrics m;
    m.em = h_output * ShxTextShapes::kEmFactor;
    m.pitch = ShxTextShapes::LinePitch(h_output, line_gap_factor);
    m.total_h = ShxTextShapes::BlockHeight(m.pitch, m.em, line_count);

    m.base0 = v_align == 1 ? m.total_h - m.em
            : v_align == 2 ? m.total_h * 0.5 - (m.em + h_output) * 0.5
            : v_align == 3 ? -m.em
            : 0.0;
    return m;
}

bool ShxRunsCovered(const TextRequest& text, const std::vector<MTextLine>& lines) {
    if (text.main_font == nullptr && text.big_font == nullptr) return false;
    if (MTextParser::HasNonShxRunFont(text.text)) return false;
    for (const auto& line : lines) {
        std::string composed;
        for (const auto& run : line.runs) composed += ComposedText(run);

        if (composed.find_first_not_of(" \t\r\n") == std::string::npos) continue;
        if (!ShxTextShapes::Covers(text.main_font.get(), text.big_font.get(), composed))
            return false;
    }
    return true;
}

std::vector<MTextLinePlan> PlanShxRunLines(const std::vector<MTextLine>& lines,
                                           const TextRequest& text, const double h_output,
                                           const double world_to_px, const bool dark) {
    std::vector<MTextLinePlan> plans;
    plans.reserve(lines.size());
    const double base_wf = text.width_factor > 0.0 ? text.width_factor : 1.0;
    for (const auto& line : lines) {
        MTextLinePlan plan;
        for (const auto& run : line.runs) {
            MTextRunEntry e;

            e.color = run.has_aci
                          ? AdaptInkForBackground(AciRgb(static_cast<std::uint16_t>(run.aci)), dark)
                          : (text.color & 0xFFFFFFu);
            e.underline = run.underline;
            e.strike_through = run.strike_through;
            e.is_stack = run.IsStack();
            e.seg.main_font = text.main_font.get();
            e.seg.big_font = text.big_font.get();

            if (!run.font_spec.empty() && IsShxFileName(run.font_spec)) {
                if (auto f = ShxBuiltinFonts::Load(run.font_spec)) {
                    e.run_font = std::move(f);
                    e.seg.main_font = e.run_font.get();
                }
            }

            const double cap = run.has_absolute_height ? run.absolute_height * world_to_px
                                                       : h_output * run.height_scale;
            e.seg.cap_px = cap > 0.0 ? cap : h_output;
            e.seg.wf = run.has_width_factor && run.width_factor > 0.0 ? run.width_factor : base_wf;
            e.seg.oblique = run.has_oblique
                                ? run.oblique_rad
                                : (std::isfinite(text.oblique_angle) ? text.oblique_angle : 0.0);

            if (run.IsStack() && run.stack_kind == '^' && !run.stack_top.empty() &&
                !run.stack_bottom.empty()) {

                MTextRunEntry top = e;
                top.seg.text = run.stack_top;
                top.raise = e.seg.cap_px;
                top.advance = 0.0;
                MTextRunEntry bottom = e;
                bottom.seg.text = run.stack_bottom;
                bottom.raise = 0.0;
                const double w_top = ShxTextShapes::Measure(top.seg);
                const double w_bot = ShxTextShapes::Measure(bottom.seg);
                bottom.advance = std::max(w_top, w_bot);
                plan.entries.push_back(std::move(top));
                plan.entries.push_back(std::move(bottom));
                plan.width += bottom.advance;
            } else if (run.IsStack() && (run.stack_kind == '/' || run.stack_kind == '#') &&
                       !run.stack_top.empty() && !run.stack_bottom.empty()) {

                const double cap = e.seg.cap_px;
                MTextRunEntry top = e;
                top.seg.text = run.stack_top;
                top.raise = 0.5 * cap;
                top.advance = 0.0;
                MTextRunEntry bottom = e;
                bottom.seg.text = run.stack_bottom;
                bottom.raise = -0.5 * cap;
                const double w_top = ShxTextShapes::Measure(top.seg);
                const double w_bot = ShxTextShapes::Measure(bottom.seg);
                const double block_w = std::max(w_top, w_bot);
                bottom.advance = block_w;
                MTextRunEntry bar = e;
                bar.seg.text.clear();
                bar.raise = 0.0;
                bar.advance = block_w;
                bar.stack_bar_kind = run.stack_kind;
                bar.stack_bar_y = 0.5 * cap;
                bar.stack_bar_span = run.stack_kind == '#' ? 0.6 * cap : 0.0;
                plan.entries.push_back(std::move(top));
                plan.entries.push_back(std::move(bottom));
                plan.entries.push_back(std::move(bar));
                plan.width += block_w;
            } else {
                e.seg.text = ComposedText(run);
                if (e.seg.text.empty()) continue;
                e.raise = 0.0;
                e.advance = ShxTextShapes::Measure(e.seg);
                plan.width += e.advance;
                plan.entries.push_back(std::move(e));
            }
        }
        plans.push_back(std::move(plan));
    }
    return plans;
}

}
