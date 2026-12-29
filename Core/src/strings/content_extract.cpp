#include "dwg/core/strings/content_extract.hpp"

#include <algorithm>
#include <string>
#include <unordered_set>
#include <unordered_map>

#include "dwg/core/document.hpp"
#include "dwg/core/compression/literal_scanner.hpp"

namespace dwg::core {
namespace {

bool HasAsciiLetter(std::string_view v) {
    for (const char ch : v) {
        const auto b = static_cast<unsigned char>(ch);
        if ((b >= 'a' && b <= 'z') || (b >= 'A' && b <= 'Z')) return true;
    }
    return false;
}

char32_t DecodeOne(const std::string& v, std::size_t i, int& consume) {
    const auto b0 = static_cast<unsigned char>(v[i]);
    if (b0 < 0x80) {
        consume = 1;
        return b0;
    }
    if ((b0 & 0xE0) == 0xC0 && i + 1 < v.size() && (v[i + 1] & 0xC0) == 0x80) {
        consume = 2;
        return (static_cast<char32_t>(b0 & 0x1F) << 6) |
               static_cast<char32_t>(v[i + 1] & 0x3F);
    }
    if ((b0 & 0xF0) == 0xE0 && i + 2 < v.size() && (v[i + 1] & 0xC0) == 0x80 &&
        (v[i + 2] & 0xC0) == 0x80) {
        consume = 3;
        return (static_cast<char32_t>(b0 & 0x0F) << 12) |
               (static_cast<char32_t>(v[i + 1] & 0x3F) << 6) |
               static_cast<char32_t>(v[i + 2] & 0x3F);
    }
    consume = 1;
    return b0;
}

bool IsMeaningful(const std::string& v) {
    std::size_t i = 0;
    bool all_digit = !v.empty();
    int digits = 0;
    while (i < v.size()) {
        int consume = 0;
        const char32_t cp = DecodeOne(v, i, consume);
        i += static_cast<std::size_t>(consume);
        if ((cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z')) return true;
        if (cp >= 0x4E00 && cp <= 0x9FFF) return true;
        const bool digit = (cp >= U'0' && cp <= U'9') || (cp >= 0xFF10 && cp <= 0xFF19);
        if (digit) ++digits;
        else all_digit = false;
    }
    return all_digit && digits >= 4;
}

std::string TrimValue(const std::string& v) {
    auto is_ws = [](unsigned char b) {
        return b == ' ' || b == '\t' || b == '\n' || b == '\v' || b == '\f' ||
               b == '\r' || b == 0xA0;
    };
    std::size_t b = 0, e = v.size();
    while (b < e && is_ws(static_cast<unsigned char>(v[b]))) ++b;
    while (e > b && is_ws(static_cast<unsigned char>(v[e - 1]))) --e;
    while (e > b && v[e - 1] == '\0') --e;
    return v.substr(b, e - b);
}

}

std::vector<ExtractedString> ExtractStrings(const Document& doc, int max_length) {
    std::vector<ExtractedString> results;
    const auto raw = doc.RawBytes();

    {
        auto mined = StringExtractor::Extract(raw, 0, false);
        results.insert(results.end(), mined.begin(), mined.end());
    }
    const auto& sections = doc.Sections();
    bool decoded_available = false;
    for (const auto& s : sections) {
        if (!s.Data().empty()) {
            decoded_available = true;
            break;
        }
    }
    if (decoded_available) {
        for (const auto& s : sections) {
            if (s.Data().empty()) continue;
            auto mined = StringExtractor::Extract(s.Data(), s.DataOffset(), s.IsCompressed());
            results.insert(results.end(), mined.begin(), mined.end());
        }
    }

    for (const auto& hit : LiteralScanner::Scan(raw)) {
        results.push_back(
            StringExtractor::Classify(hit.offset, hit.text, true));
    }

    std::vector<ExtractedString> filtered;
    for (auto& r : results) {
        r.value = TrimValue(r.value);
        if (static_cast<int>(r.value.size()) > max_length) continue;
        if (r.value.empty()) continue;
        if (!IsMeaningful(r.value)) continue;
        filtered.push_back(std::move(r));
    }
    std::stable_sort(filtered.begin(), filtered.end(),
                     [](const ExtractedString& a, const ExtractedString& b) {
                         return a.offset < b.offset;
                     });
    std::vector<ExtractedString> out;
    std::unordered_set<std::string> seen;
    for (auto& r : filtered) {
        if (seen.insert(r.value).second) out.push_back(std::move(r));
    }
    return out;
}

int StringRank(StringKind kind) {
    switch (kind) {
        case StringKind::ClassName: return 0;
        case StringKind::FontRef: return 1;
        case StringKind::Path: return 2;
        case StringKind::SymbolTable: return 3;
        default: return 4;
    }
}

std::vector<ClassOccurrence> ScanObjectClasses(const Document& doc) {
    const auto raw = doc.RawBytes();
    const auto& sections = doc.Sections();

    std::vector<ClassOccurrence> merged;
    std::unordered_map<std::string, std::size_t> index;
    auto merge_one = [&](const ClassOccurrence& occ) {
        const auto it = index.find(occ.class_name);
        if (it != index.end()) {
            merged[it->second].count += occ.count;
        } else {
            index.emplace(occ.class_name, merged.size());
            merged.push_back(occ);
        }
    };

    bool any = false;
    for (const auto& s : sections) {
        if (!s.Data().empty()) any = true;
    }
    if (!any) {
        for (const auto& occ : ObjectScanner::ScanClasses(raw)) merge_one(occ);
    } else {
        for (const auto& s : sections) {
            if (s.Data().empty()) continue;
            for (const auto& occ : ObjectScanner::ScanClasses(s.Data())) merge_one(occ);
        }
    }

    for (const auto& hit : LiteralScanner::Scan(raw)) {
        std::string v = TrimValue(hit.text);
        const bool class_like = v.starts_with("AcDb") || v.starts_with("Acad");
        if (!class_like) continue;

        std::size_t cut = 0;
        while (cut < v.size()) {
            const auto b = static_cast<unsigned char>(v[cut]);
            const bool ok = (b >= 'a' && b <= 'z') || (b >= 'A' && b <= 'Z') ||
                            (b >= '0' && b <= '9') || b == '_' || b == ':';
            if (!ok) break;
            ++cut;
        }
        if (cut < 5) continue;
        const std::string name = v.substr(0, cut);
        const auto it = index.find(name);
        if (it != index.end()) merged[it->second].count += 1;
        else {
            index.emplace(name, merged.size());
            merged.push_back(ClassOccurrence{name, 1});
        }
    }

    std::stable_sort(merged.begin(), merged.end(),
                     [](const ClassOccurrence& a, const ClassOccurrence& b) {
                         return a.count > b.count;
                     });
    return merged;
}

bool HasPreviewBitmap(const Document& doc) {
    const auto addr = doc.PreviewAddress();
    if (!addr) return false;
    const auto raw = doc.RawBytes();
    return *addr + 2 <= raw.size() && raw[*addr] == static_cast<std::uint8_t>('B') &&
           raw[*addr + 1] == static_cast<std::uint8_t>('M');
}

std::optional<std::vector<std::uint8_t>> TryExtractPreview(const Document& doc) {
    const auto addr_opt = doc.PreviewAddress();
    if (!addr_opt) return std::nullopt;
    const auto addr = static_cast<std::size_t>(*addr_opt);
    const auto raw = doc.RawBytes();
    if (addr + 8 > raw.size()) return std::nullopt;

    if (raw[addr] == static_cast<std::uint8_t>('B') &&
        raw[addr + 1] == static_cast<std::uint8_t>('M') && addr + 6 <= raw.size()) {
        const std::uint32_t bmp_size = static_cast<std::uint32_t>(raw[addr + 2]) |
                                       (static_cast<std::uint32_t>(raw[addr + 3]) << 8) |
                                       (static_cast<std::uint32_t>(raw[addr + 4]) << 16) |
                                       (static_cast<std::uint32_t>(raw[addr + 5]) << 24);
        if (bmp_size >= 14 && bmp_size <= raw.size() - addr)
            return std::vector<std::uint8_t>(raw.begin() + static_cast<std::ptrdiff_t>(addr),
                                             raw.begin() + static_cast<std::ptrdiff_t>(addr + bmp_size));

        return std::vector<std::uint8_t>(raw.begin() + static_cast<std::ptrdiff_t>(addr),
                                         raw.end());
    }
    return std::nullopt;
}

}
