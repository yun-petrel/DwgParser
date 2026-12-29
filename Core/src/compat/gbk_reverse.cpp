#include "dwg/core/compat/gbk.hpp"

#include <algorithm>
#include <cstddef>

namespace dwg::core::compat {
namespace {

#include "gbk_reverse.inc"

}

std::uint16_t UnicodeToGbk(std::uint32_t codepoint) noexcept {
    if (codepoint < 0x80 || codepoint > 0xFFFF) return 0;
    const auto* first = kUnicodeToGbk;
    const auto* last = kUnicodeToGbk +
                       (sizeof(kUnicodeToGbk) / sizeof(kUnicodeToGbk[0]));
    const auto* it = std::lower_bound(
        first, last, codepoint,
        [](const std::uint16_t (&row)[2], std::uint32_t cp) { return row[0] < cp; });
    if (it == last || (*it)[0] != codepoint) return 0;
    return (*it)[1];
}

}
