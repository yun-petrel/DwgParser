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
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "dwg/rendering/draw_device.hpp"
#include "dwg/rendering/mtext_parser.hpp"
#include "dwg/rendering/shx_text_shapes.hpp"
#include "dwg/rendering/text_backend.hpp"
#include "text_ink_span.hpp"

namespace dwg::rendering::detail {

struct LegacyTextBackend {
    std::unique_ptr<TtfFallbackTextBackend> ttf;
    std::unique_ptr<ShxTextBackend> shx;
    const TextBackend* backend = nullptr;
};

[[nodiscard]] LegacyTextBackend SelectLegacyTextBackend(const TextRequest& text,
                                                        const TextBackend& default_backend);

struct LegacyTextLinePlan {
    std::string text;
    double width = 0.0;
    double cursor = 0.0;
    double baseline = 0.0;
    bool blank = false;
};

struct LegacyTextPlan {
    std::vector<LegacyTextLinePlan> lines;
};

[[nodiscard]] LegacyTextPlan BuildLegacyTextPlan(const TextRequest& text, double height,
                                                 const TextBackend& backend);

[[nodiscard]] inline double LegacyDecorY(const TextRequest& text, double height) noexcept {
    return text.underline ? -height * 0.15 : -height * 0.5;
}

struct SvgLegacyShxLinePlan {
    bool blank = false;

    ShxTextSeg seg;
    double width = 0.0;
    double cursor = 0.0;
    double base_eff = 0.0;
};

struct SvgLegacyShxPlan {
    bool shx_ok = false;

    std::vector<SvgLegacyShxLinePlan> lines;
};

[[nodiscard]] SvgLegacyShxPlan BuildSvgLegacyShxPlan(const TextRequest& text, double height);

struct SvgLegacyHostLinePlan {
    std::string text;
    double dx = 0.0;
};

struct SvgLegacyHostPlan {
    bool multi_line = false;
    std::vector<SvgLegacyHostLinePlan> rows;
    double h = 0.0;
    double pitch = 0.0;
    double base0 = 0.0;
    double host_wf = 1.0;
    double host_shear = 0.0;
    bool has_host_affine = false;
};

[[nodiscard]] SvgLegacyHostPlan BuildSvgLegacyHostPlan(const TextRequest& text, double h_multi,
                                                       double h_single);

[[nodiscard]] std::unique_ptr<TtfFallbackTextBackend> SvgTtfBackendForFamily(
    const std::string& family, bool bold, bool italic, int charset, double width_factor = 1.0,
    double oblique_angle = 0.0);

[[nodiscard]] bool MeasureSvgHostLineInk(const TextRequest& text, std::string_view line,
                                         double h_out, double& width, double& dx);

[[nodiscard]] double StackScale(const MTextRun& run, double h_world);

[[nodiscard]] bool IsCaretStack(const MTextRun& run);

[[nodiscard]] std::string ComposedText(const MTextRun& run);

struct SvgShxRunEntry {
    ShxTextSeg seg;
    double raise = 0.0;
    double advance = 0.0;
    char bar_kind = 0;
    double bar_y = 0.0;
    double bar_span = 0.0;
};

struct SvgShxRunLinePlan {
    std::vector<SvgShxRunEntry> entries;
    double width = 0.0;
    double cursor = 0.0;
    double baseline_ly = 0.0;
};

[[nodiscard]] SvgShxRunLinePlan BuildSvgShxRunLinePlan(const TextRequest& text,
                                                       const MTextLine& line, double h,
                                                       double h_world, double pitch, double base0,
                                                       std::size_t line_index);

struct FallbackRunBackendSet {
    FallbackRunBackendSet() = default;
    FallbackRunBackendSet(const FallbackRunBackendSet&) = delete;
    FallbackRunBackendSet& operator=(const FallbackRunBackendSet&) = delete;
    FallbackRunBackendSet(FallbackRunBackendSet&&) noexcept = default;
    FallbackRunBackendSet& operator=(FallbackRunBackendSet&&) noexcept = default;
    std::unique_ptr<TtfFallbackTextBackend> ttf;
    std::unique_ptr<ShxTextBackend> shx;
    const TextBackend* base = nullptr;
    std::vector<std::unique_ptr<TextBackend>> owned;
    std::unordered_map<std::string, const TextBackend*> cache;

    [[nodiscard]] const TextBackend* Resolve(const TextRequest& text, const MTextRun& run);
};

struct FallbackTextSeg {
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

struct FallbackTextLinePlan {
    std::vector<FallbackTextSeg> segs;
    double width = 0.0;
    double cursor = 0.0;
    double baseline_ly = 0.0;
};

struct FallbackTextPlan {
    FallbackRunBackendSet backends;
    std::vector<FallbackTextLinePlan> lines;
};

[[nodiscard]] FallbackTextPlan BuildFallbackTextPlan(const TextRequest& text,
                                                      const std::vector<MTextLine>& lines,
                                                      double h, double world_to_px, bool dark,
                                                      const TextBackend& default_backend);

[[nodiscard]] double EstAdvanceEm(std::string_view text);

[[nodiscard]] bool MeasureSvgRunInk(const TextRequest& text, const MTextRun& run, double run_h,
                                    double& x, InkSpan& span);

struct SvgMarkupEmit {
    std::string text;
    double x = 0.0;
    double y = 0.0;
    double font_size = 0.0;
    double wf = 1.0;
    double shear = 0.0;
    std::string family;
    bool bold = false;
    bool italic = false;
    std::uint32_t fill = 0;
};

struct SvgMarkupSpan {
    std::string text;
    std::string family;
    std::uint32_t fill = 0;
    bool has_fill = false;
    bool bold = false;
    bool italic = false;
    bool has_font_size = false;
    double font_size = 0.0;
    bool has_dx = false;
    double dx = 0.0;
    bool dx_is_em = false;
    signed char dy_em = 0;
    bool wrap = true;
};

struct SvgMarkupLinePlan {
    double baseline = 0.0;
    bool affine = false;
    std::vector<SvgMarkupEmit> emits;
    double dx = 0.0;
    std::vector<SvgMarkupSpan> spans;
};

struct SvgMarkupPlan {
    double h = 0.0;
    bool has_stack = false;
    bool has_run_style = false;
    bool has_run_affine = false;
    std::vector<SvgMarkupLinePlan> lines;
};

[[nodiscard]] SvgMarkupPlan BuildSvgMarkupPlan(const TextRequest& text,
                                                const std::vector<MTextLine>& lines,
                                                double h_world, double h, double world_to_px,
                                                bool dark, std::uint32_t default_ink);

}
