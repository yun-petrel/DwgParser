#pragma once

#include <string>
#include <string_view>

#include "dwg/rendering/draw_device.hpp"
#include "dwg/rendering/mtext_parser.hpp"
#include "dwg/rendering/shx_text_shapes.hpp"

namespace dwg::rendering {

struct MTextWrap {

    static constexpr double kCjkSquareAdvance = 1.30;

    static constexpr double kCjkWrapEmFactor = 1.42;

    static constexpr double kCjkEmFactor = 1.4483;

    [[nodiscard]] static std::string Wrap(std::string_view raw, double rect_width,
                                          double base_em, const ShxFont* shx_main,
                                          const ShxFont* shx_big);

    [[nodiscard]] static double WrapEm(double em_factor, double height,
                                       std::string_view raw, bool style_unknown);

    [[nodiscard]] static std::string Apply(const TextRequest& text);

    [[nodiscard]] static bool AllFullWidth(std::string_view s);
};

}
