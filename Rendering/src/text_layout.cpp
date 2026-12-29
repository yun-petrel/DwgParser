#include "dwg/rendering/text_layout.hpp"

#include "dwg/rendering/mtext_layout.hpp"
#include "dwg/rendering/shx_text_shapes.hpp"

namespace dwg::rendering {
namespace {

bool IsBlankLine(const std::string& s) noexcept {
    for (const char c : s) {
        if (c != ' ' && c != '\t') return false;
    }
    return true;
}

}

bool TextLayout::BlankLine(std::size_t li) const noexcept {
    return li < lines.size() && IsBlankLine(lines[li]);
}

TextLayout LayoutText(const TextRequest& text, double h) {
    TextLayout lay;

    const std::string flat = ShxTextShapes::SanitizeText(text.text);
    std::string line;
    for (const char c : flat) {
        if (c == '\n') {
            lay.lines.push_back(line);
            line.clear();
        } else {
            line.push_back(c);
        }
    }
    lay.lines.push_back(line);

    const MTextBlockMetrics block = ComputeBlockLayout(
        h, text.line_gap, text.vertical_align, static_cast<int>(lay.lines.size()));
    lay.em = block.em;
    lay.pitch = block.pitch;
    lay.total_h = block.total_h;
    lay.base0 = block.base0;
    return lay;
}

double LineCursor(std::uint8_t h_align, double line_width) {
    if (h_align == 1 || h_align == 4) return -line_width * 0.5;
    if (h_align == 2) return -line_width;
    return 0.0;
}

}
