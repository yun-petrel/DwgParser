#pragma once

#include <memory>
#include <string>
#include <utility>

#include "dwg/rendering/shx_font.hpp"

namespace dwg::rendering {

struct StyleShxFonts {

    static constexpr const char* kDefaultFontFile = "txt.shx";

    static std::pair<std::shared_ptr<const ShxFont>, std::shared_ptr<const ShxFont>>
    Pair(const std::string& font_file, const std::string& bigfont_file);

    static std::string MainFile(const std::string& font_file);

    static std::shared_ptr<const ShxFont> FontFromShxRun(const std::string& content);
};

}
