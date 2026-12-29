#include "dwg/core/strings/string_extractor.hpp"

#include <algorithm>

namespace dwg::core {
namespace {

bool IsPrintable(std::uint8_t b) { return (b >= 0x20 && b <= 0x7E) || b >= 0xA0; }

bool IsCjk(char32_t c) {
    return (c & 0xFF) != 0u &&
           ((c >= 0x4E00 && c <= 0x9FFF) || (c >= 0xFF00 && c <= 0xFFEF));
}

bool IsUtf16Ascii(char32_t c) { return (c >= 0x20 && c <= 0x7E) || (c >= 0xA0 && c <= 0xFF); }

void AppendUtf8(std::string& out, char32_t c) {
    if (c < 0x80) {
        out.push_back(static_cast<char>(c));
    } else if (c < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (c >> 6)));
        out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xE0 | (c >> 12)));
        out.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
    }
}

bool LooksLikeUtf16Run(std::span<const std::uint8_t> data, int start, int len) {
    const auto lim = static_cast<int>(std::min<std::size_t>(start + len, data.size()));
    for (int k = start + 1; k < lim; k += 2)
        if (data[static_cast<std::size_t>(k)] != 0) return false;
    return true;
}

std::vector<ExtractedString> ScanAscii(std::span<const std::uint8_t> data,
                                       std::int64_t base_offset, bool dec) {
    std::vector<ExtractedString> results;
    std::string run;
    int start = 0;
    for (std::size_t i = 0; i <= data.size(); ++i) {
        const bool printable = i < data.size() && IsPrintable(data[i]);
        if (printable) {
            if (run.empty()) start = static_cast<int>(i);
            run.push_back(static_cast<char>(data[i]));
            continue;
        }

        bool has_high = false;
        for (const char ch : run) {
            if (static_cast<std::uint8_t>(ch) > 0x7E) {
                has_high = true;
                break;
            }
        }
        const int threshold = has_high ? StringExtractor::kMinLength + 3
                                       : StringExtractor::kMinLength;
        if (static_cast<int>(run.size()) >= threshold)
            results.push_back(StringExtractor::Classify(base_offset + start, run, dec));
        run.clear();
    }
    return results;
}

std::vector<ExtractedString> ScanUtf16(std::span<const std::uint8_t> data,
                                       std::int64_t base_offset, bool dec) {
    std::vector<ExtractedString> results;
    std::size_t i = 0;
    while (i + 1 < data.size()) {
        const auto start = static_cast<int>(i);
        std::string text;
        std::vector<char32_t> units;
        int cjk_run = 0, max_cjk_run = 0;
        while (i + 1 < data.size()) {
            const auto c = static_cast<char32_t>(data[i]) |
                           (static_cast<char32_t>(data[i + 1]) << 8);
            if (c == 0 || c < 0x20 || c == 0xFFFF || (c >= 0x7F && c < 0xA0))
                break;
            if (IsCjk(c)) {
                ++cjk_run;
                if (cjk_run > max_cjk_run) max_cjk_run = cjk_run;
                units.push_back(c);
                i += 2;
                continue;
            }
            cjk_run = 0;
            if (IsUtf16Ascii(c)) {
                units.push_back(c);
                i += 2;
                continue;
            }
            break;
        }
        const bool ascii_only = max_cjk_run == 0;
        bool accept = static_cast<int>(units.size()) >= StringExtractor::kMinLength;
        if (accept) {
            if (ascii_only) {
                accept = LooksLikeUtf16Run(data, start, static_cast<int>(units.size()) * 2);
            } else {
                for (const char32_t u : units) {
                    if (!IsCjk(u)) {
                        accept = false;
                        break;
                    }
                }
            }
        }
        if (accept) {
            for (const char32_t u : units) AppendUtf8(text, u);
            results.push_back(StringExtractor::Classify(base_offset + start, text, dec));
        }
        i = std::max<std::size_t>(i + 2, static_cast<std::size_t>(start) + 2);
    }
    return results;
}

}

std::vector<ExtractedString> StringExtractor::Extract(std::span<const std::uint8_t> data,
                                                      std::int64_t base_offset,
                                                      bool from_decompressed) {
    std::vector<ExtractedString> results;
    auto ascii = ScanAscii(data, base_offset, from_decompressed);
    auto utf16 = ScanUtf16(data, base_offset, from_decompressed);
    results.reserve(ascii.size() + utf16.size());
    results.insert(results.end(), ascii.begin(), ascii.end());
    results.insert(results.end(), utf16.begin(), utf16.end());
    return results;
}

ExtractedString StringExtractor::Classify(std::int64_t offset, std::string value,
                                          bool from_decompressed) {
    ExtractedString s;
    s.offset = offset;
    s.value = std::move(value);
    s.kind = ClassifyValue(s.value);
    s.from_decompressed = from_decompressed;
    return s;
}

StringKind StringExtractor::ClassifyValue(std::string_view v) {
    if (v.starts_with("AcDb") || v.starts_with("Acad")) return StringKind::ClassName;
    auto ci_end = [&](std::string_view suffix) {
        if (v.size() < suffix.size()) return false;
        for (std::size_t k = 0; k < suffix.size(); ++k) {
            const char a = v[v.size() - suffix.size() + k];
            const char b = suffix[k];
            const char la = (a >= 'A' && a <= 'Z') ? static_cast<char>(a + 32) : a;
            const char lb = (b >= 'A' && b <= 'Z') ? static_cast<char>(b + 32) : b;
            if (la != lb) return false;
        }
        return true;
    };
    if (ci_end(".shx") || ci_end(".ttf")) return StringKind::FontRef;
    if (v.find(':') != std::string_view::npos || v.find('/') != std::string_view::npos)
        return StringKind::Path;
    auto ci_start = [&](std::string_view prefix) {
        if (v.size() < prefix.size()) return false;
        for (std::size_t k = 0; k < prefix.size(); ++k) {
            const char a = v[k];
            const char b = prefix[k];
            const char la = (a >= 'A' && a <= 'Z') ? static_cast<char>(a + 32) : a;
            const char lb = (b >= 'A' && b <= 'Z') ? static_cast<char>(b + 32) : b;
            if (la != lb) return false;
        }
        return true;
    };
    if (ci_start("*Model_Space") || ci_start("*Paper_Space")) return StringKind::SymbolTable;
    return StringKind::Text;
}

}
