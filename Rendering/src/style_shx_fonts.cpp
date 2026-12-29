#include "dwg/rendering/style_shx_fonts.hpp"

#include <cctype>

namespace dwg::rendering {
namespace {

bool IsShxName(const std::string& name) {
    if (name.size() < 4) return false;
    const std::size_t dot = name.rfind('.');
    if (dot == std::string::npos || name.size() - dot != 4) return false;
    for (std::size_t i = dot + 1; i < name.size(); ++i) {
        const char c = static_cast<char>(std::tolower(static_cast<unsigned char>(name[i])));
        if (c != "shx"[i - dot - 1]) return false;
    }
    return true;
}

}

std::pair<std::shared_ptr<const ShxFont>, std::shared_ptr<const ShxFont>>
StyleShxFonts::Pair(const std::string& font_file, const std::string& bigfont_file) {
    std::shared_ptr<const ShxFont> main = nullptr;
    std::shared_ptr<const ShxFont> big = nullptr;
    if (font_file.empty()) {
        main = ShxBuiltinFonts::Load(kDefaultFontFile);
    } else if (IsShxName(font_file)) {
        main = ShxBuiltinFonts::Load(font_file);
    }
    if (!bigfont_file.empty() && IsShxName(bigfont_file)) {
        big = ShxBuiltinFonts::Load(bigfont_file);
    }
    return {std::move(main), std::move(big)};
}

std::string StyleShxFonts::MainFile(const std::string& font_file) {
    return font_file.empty() ? std::string(kDefaultFontFile) : font_file;
}

std::shared_ptr<const ShxFont> StyleShxFonts::FontFromShxRun(const std::string& content) {
    for (std::size_t ci = 0; ci + 1 < content.size(); ++ci) {
        if (content[ci] != '\\' || (content[ci + 1] != 'F' && content[ci + 1] != 'f'))
            continue;
        const std::size_t semi = content.find(';', ci + 2);
        if (semi == std::string::npos) break;
        std::string fname = content.substr(ci + 2, semi - ci - 2);
        const auto first = fname.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) {
            ci = semi;
            continue;
        }
        fname = fname.substr(first, fname.find_last_not_of(" \t\r\n") - first + 1);
        if (IsShxName(fname)) {
            auto font = ShxBuiltinFonts::Load(fname);
            if (font != nullptr) return font;
        }
        ci = semi;
    }
    return nullptr;
}

}
