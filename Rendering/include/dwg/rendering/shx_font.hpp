#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace dwg::rendering {

struct ShxGlyph {

    std::vector<std::vector<double>> strokes;

    double advance = 0.0;

    double advance_y = 0.0;
};

class ShxFont {
public:

    [[nodiscard]] static std::unique_ptr<ShxFont> TryLoad(const std::uint8_t* data,
                                                          std::size_t size);

    [[nodiscard]] const std::string& Name() const noexcept { return name_; }

    [[nodiscard]] int Above() const noexcept { return above_; }

    [[nodiscard]] int Below() const noexcept { return below_; }

    [[nodiscard]] bool IsBigFont() const noexcept { return is_big_font_; }

    [[nodiscard]] bool IsComplex() const noexcept { return is_complex_; }

    [[nodiscard]] bool HasChar(char32_t ch) const;

    [[nodiscard]] std::unique_ptr<ShxGlyph> DecodeChar(char32_t ch, bool vertical = false) const;

    [[nodiscard]] bool HasGlyph(int codepoint) const {
        return codes_.find(codepoint) != codes_.end();
    }

    [[nodiscard]] static std::uint16_t BigFontCode(char32_t ch);

private:
    std::string name_;
    int above_ = 8;
    int below_ = 2;
    bool is_big_font_ = false;
    bool is_complex_ = false;
    bool extended_ = false;
    std::map<int, std::vector<std::uint8_t>> codes_;

    [[nodiscard]] std::unique_ptr<ShxGlyph> Decode(int codepoint, bool vertical) const;

    friend class ShxGlyphRenderer;
};

class ShxBuiltinFonts {
public:

    [[nodiscard]] static std::shared_ptr<const ShxFont> Load(std::string_view font_file_name);

    [[nodiscard]] static bool Contains(std::string_view font_file_name);

    [[nodiscard]] static std::string ExtensionFontDir();

    static void SetExtensionFontDirForTest(const std::string& dir_utf8);
};

}
