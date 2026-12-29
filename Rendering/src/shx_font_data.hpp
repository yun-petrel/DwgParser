#pragma once

#include <cstddef>
#include <cstdint>

namespace dwg::rendering {

struct ShxFontData {
    const char* file_name;
    const std::uint8_t* data;
    std::size_t size;
};

extern const ShxFontData kBuiltinShxFonts[];
extern const std::size_t kBuiltinShxFontCount;

}
