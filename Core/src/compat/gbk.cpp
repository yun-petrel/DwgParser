#include "dwg/core/compat/gbk.hpp"

#include <cstddef>

namespace dwg::core::compat {
namespace {

constexpr int kLeadMin = 0x81;
constexpr int kLeadMax = 0xFE;
constexpr int kTrailMin = 0x40;
constexpr int kTrailMax = 0xFE;
constexpr int kTrailSpan = kTrailMax - kTrailMin + 1;

void AppendUtf8(std::string& out, std::uint32_t cp) {
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {

        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

#include "gbk_table.inc"

}

std::uint32_t GbkToUnicode(std::uint8_t lead, std::uint8_t trail) noexcept {
    if (lead < kLeadMin || lead > kLeadMax) return 0;
    if (trail < kTrailMin || trail > kTrailMax || trail == 0x7F) return 0;
    const auto idx = static_cast<std::size_t>(lead - kLeadMin) * kTrailSpan +
                     static_cast<std::size_t>(trail - kTrailMin);
    return kGbkToUnicode[idx];
}

bool TryDecodeGbk(std::span<const std::uint8_t> bytes, std::string& utf8_out) {
    utf8_out.clear();
    utf8_out.reserve(bytes.size());
    std::size_t i = 0;
    while (i < bytes.size()) {
        const std::uint8_t b = bytes[i];
        if (b < 0x80) {
            utf8_out.push_back(static_cast<char>(b));
            ++i;
            continue;
        }

        if (b == 0x80) {
            AppendUtf8(utf8_out, 0x20AC);
            ++i;
            continue;
        }
        if (b < kLeadMin || b > kLeadMax || i + 1 >= bytes.size()) return false;
        const std::uint32_t cp = GbkToUnicode(b, bytes[i + 1]);
        if (cp == 0) return false;
        AppendUtf8(utf8_out, cp);
        i += 2;
    }
    return true;
}

}
