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

#include <cstdint>
#include <memory>
#include <vector>

#include "dwg/rendering/draw_device.hpp"
#include "dwg/rendering/mtext_parser.hpp"
#include "dwg/rendering/shx_text_shapes.hpp"

namespace dwg::rendering {

struct MTextRunEntry {
    ShxTextSeg seg;
    std::shared_ptr<const ShxFont> run_font;
    double raise = 0.0;
    double advance = 0.0;
    std::uint32_t color = 0;
    bool underline = false;
    bool strike_through = false;
    bool is_stack = false;

    char stack_bar_kind = 0;

    double stack_bar_y = 0.0;

    double stack_bar_span = 0.0;
};

struct MTextLinePlan {
    std::vector<MTextRunEntry> entries;
    double width = 0.0;
};

struct MTextBlockMetrics {
    double pitch = 0.0;
    double em = 0.0;
    double total_h = 0.0;
    double base0 = 0.0;

    [[nodiscard]] double LineBaseline(int line_index) const noexcept {
        return base0 - static_cast<double>(line_index) * pitch;
    }
};

[[nodiscard]] MTextBlockMetrics ComputeBlockLayout(double h_output, double line_gap_factor,
                                                   int v_align, int line_count);

[[nodiscard]] bool ShxRunsCovered(const TextRequest& text, const std::vector<MTextLine>& lines);

[[nodiscard]] std::vector<MTextLinePlan> PlanShxRunLines(const std::vector<MTextLine>& lines,
                                                         const TextRequest& text,
                                                         double h_output, double world_to_px,
                                                         bool dark = false);

}
