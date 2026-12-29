#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "dwg/rendering/draw_device.hpp"

namespace dwg::rendering {

struct TextLayout {

    std::vector<std::string> lines;
    double em = 0.0;
    double pitch = 0.0;
    double total_h = 0.0;

    double base0 = 0.0;

    [[nodiscard]] double Baseline(std::size_t li) const noexcept {
        return base0 - static_cast<double>(li) * pitch;
    }

    [[nodiscard]] bool BlankLine(std::size_t li) const noexcept;
};

[[nodiscard]] TextLayout LayoutText(const TextRequest& text, double h);

[[nodiscard]] double LineCursor(std::uint8_t h_align, double line_width);

}
