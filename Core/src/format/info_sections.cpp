#include "dwg/core/format/info_sections.hpp"

#include <cstddef>
#include <string>
#include <vector>

#include "dwg/core/format/summary_info.hpp"

namespace dwg::core::format {
namespace {

constexpr std::uint16_t kCp1252High[32] = {
    0x20AC, 0xFFFD, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
    0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0xFFFD, 0x017D, 0xFFFD,
    0xFFFD, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
    0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0xFFFD, 0x017E, 0x0178,
};

std::uint16_t Cp1252ToUnit(std::uint8_t b) noexcept {
    return (b >= 0x80 && b <= 0x9F) ? kCp1252High[b - 0x80] : static_cast<std::uint16_t>(b);
}

std::uint8_t UnitToCp1252(std::uint16_t u) noexcept {
    if (u < 0x80 || (u >= 0xA0 && u <= 0xFF)) return static_cast<std::uint8_t>(u);
    for (std::size_t i = 0; i < 32; ++i) {
        if (kCp1252High[i] == u && u != 0xFFFD) return static_cast<std::uint8_t>(0x80 + i);
    }
    return '?';
}

std::uint16_t GetU16(std::span<const std::uint8_t> d, std::size_t off) noexcept {
    return static_cast<std::uint16_t>(d[off]) |
           static_cast<std::uint16_t>(static_cast<std::uint16_t>(d[off + 1]) << 8);
}

std::uint32_t GetU32(std::span<const std::uint8_t> d, std::size_t off) noexcept {
    return static_cast<std::uint32_t>(d[off]) | (static_cast<std::uint32_t>(d[off + 1]) << 8) |
           (static_cast<std::uint32_t>(d[off + 2]) << 16) |
           (static_cast<std::uint32_t>(d[off + 3]) << 24);
}

struct AppInfoFields {
    std::vector<std::uint16_t> name;
    std::vector<std::uint16_t> app_version;
    std::vector<std::uint16_t> comment;
    std::vector<std::uint16_t> xml;
};

bool ReadText(std::span<const std::uint8_t> d, std::size_t& pos, bool utf16,
              std::vector<std::uint16_t>& out) {
    if (pos + 2 > d.size()) return false;
    const std::size_t len = GetU16(d, pos);
    pos += 2;
    if (utf16) {
        if (pos + len * 2 > d.size()) return false;
        out.clear();
        for (std::size_t i = 0; i < len; ++i) out.push_back(GetU16(d, pos + i * 2));
        pos += len * 2;
    } else {
        if (pos + len > d.size()) return false;
        out.clear();
        for (std::size_t i = 0; i < len; ++i) out.push_back(Cp1252ToUnit(d[pos + i]));
        pos += len;
    }
    while (!out.empty() && out.back() == 0) out.pop_back();
    return true;
}

bool SkipZeroBlock(std::span<const std::uint8_t> d, std::size_t& pos, std::size_t n) {
    if (pos + n > d.size()) return false;
    pos += n;
    return true;
}

std::optional<AppInfoFields> ParseAppInfo(std::span<const std::uint8_t> d) {
    const auto parse_a = [&]() -> std::optional<AppInfoFields> {
        AppInfoFields f;
        std::size_t pos = 0;
        if (pos + 4 > d.size()) return std::nullopt;
        pos += 4;
        if (!ReadText(d, pos, true, f.name)) return std::nullopt;
        if (pos + 4 > d.size()) return std::nullopt;
        pos += 4;
        if (!SkipZeroBlock(d, pos, 16)) return std::nullopt;
        if (!ReadText(d, pos, true, f.app_version)) return std::nullopt;
        if (!SkipZeroBlock(d, pos, 16)) return std::nullopt;
        if (!ReadText(d, pos, true, f.comment)) return std::nullopt;
        if (!SkipZeroBlock(d, pos, 16)) return std::nullopt;
        if (!ReadText(d, pos, true, f.xml)) return std::nullopt;
        if (pos != d.size()) return std::nullopt;
        return f;
    };

    const auto parse_short = [&](int tail) -> std::optional<AppInfoFields> {
        AppInfoFields f;
        std::size_t pos = 0;
        if (pos + 4 > d.size()) return std::nullopt;
        pos += 4;
        if (!ReadText(d, pos, true, f.name)) return std::nullopt;
        if (pos + 4 > d.size()) return std::nullopt;
        pos += 4;
        if (!SkipZeroBlock(d, pos, 16)) return std::nullopt;
        std::vector<std::uint16_t> slot;
        if (!ReadText(d, pos, true, slot)) return std::nullopt;
        if (tail == 1) {
            if (pos + 2 > d.size()) return std::nullopt;
            pos += 2;
        } else if (tail == 2) {
            if (!SkipZeroBlock(d, pos, 16)) return std::nullopt;
        }
        if (pos != d.size()) return std::nullopt;

        std::string ascii;
        for (const auto u : slot) ascii.push_back(u < 0x80 ? static_cast<char>(u) : '?');
        if (!ascii.empty() && ascii.front() == '<') {
            f.xml = slot;
        } else {
            f.app_version = slot;
        }
        return f;
    };
    const auto parse_r18 = [&]() -> std::optional<AppInfoFields> {
        AppInfoFields f;
        std::size_t pos = 0;
        if (!ReadText(d, pos, false, f.name)) return std::nullopt;
        if (pos + 4 > d.size()) return std::nullopt;
        pos += 4;
        std::vector<std::uint16_t> konst;
        if (!ReadText(d, pos, false, konst)) return std::nullopt;
        f.app_version = konst;
        if (!ReadText(d, pos, false, f.xml)) return std::nullopt;
        if (!ReadText(d, pos, false, f.comment)) return std::nullopt;
        if (pos != d.size()) return std::nullopt;
        return f;
    };
    if (auto f = parse_a()) return f;
    if (auto f = parse_short(0)) return f;
    if (auto f = parse_short(1)) return f;
    if (auto f = parse_short(2)) return f;
    if (auto f = parse_r18()) return f;
    return std::nullopt;
}

void PutU16(std::vector<std::uint8_t>& out, std::uint16_t v) {
    out.push_back(static_cast<std::uint8_t>(v & 0xFF));
    out.push_back(static_cast<std::uint8_t>(v >> 8));
}

void PutU32(std::vector<std::uint8_t>& out, std::uint32_t v) {
    out.push_back(static_cast<std::uint8_t>(v & 0xFF));
    out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<std::uint8_t>((v >> 16) & 0xFF));
    out.push_back(static_cast<std::uint8_t>((v >> 24) & 0xFF));
}

void PutText(std::vector<std::uint8_t>& out, const std::vector<std::uint16_t>& units, bool utf16) {
    if (utf16) {
        PutU16(out, static_cast<std::uint16_t>(units.size() + 1));
        for (const auto u : units) PutU16(out, u);
        PutU16(out, 0);
    } else {
        PutU16(out, static_cast<std::uint16_t>(units.size() + 1));
        for (const auto u : units) out.push_back(UnitToCp1252(u));
        out.push_back(0);
    }
}

std::vector<std::uint8_t> EmitAppInfo(const AppInfoFields& f, InfoDialect dialect) {
    std::vector<std::uint8_t> out;
    if (dialect == InfoDialect::kR18) {
        PutText(out, f.name, false);
        PutU32(out, 2);

        PutText(out, std::vector<std::uint16_t>{'4', '0', '0', '1'}, false);
        PutText(out, f.xml, false);

        PutText(out, f.comment.empty() ? f.app_version : f.comment, false);
        return out;
    }
    PutU32(out, 2);
    PutText(out, f.name, true);
    PutU32(out, 3);
    out.resize(out.size() + 16, 0);
    PutText(out, f.app_version, true);
    out.resize(out.size() + 16, 0);
    PutText(out, f.comment, true);
    out.resize(out.size() + 16, 0);
    PutText(out, f.xml, true);
    return out;
}

}

InfoDialect InfoDialectOf(DwgVersion version) noexcept {
    const auto v = static_cast<std::uint16_t>(version);

    if (v >= static_cast<std::uint16_t>(DwgVersion::kAc1021)) return InfoDialect::kR2010;
    return InfoDialect::kR18;
}

std::optional<std::vector<std::uint8_t>> ReencodeAppInfo(
    std::span<const std::uint8_t> content, DwgVersion source, DwgVersion target) {
    const auto dst = InfoDialectOf(target);
    if (content.empty()) return std::vector<std::uint8_t>(content.begin(), content.end());
    if (InfoDialectOf(source) == dst && content.size() >= 100) {
        return std::vector<std::uint8_t>(content.begin(), content.end());
    }

    const auto fields = ParseAppInfo(content);

    if (!fields) return std::nullopt;
    return EmitAppInfo(*fields, dst);
}

std::vector<std::uint8_t> AdaptAuxHeader(std::span<const std::uint8_t> content,
                                         DwgVersion source, DwgVersion target) {
    std::vector<std::uint8_t> out(content.begin(), content.end());
    const bool src_has_tail = static_cast<std::uint16_t>(source) >=
                              static_cast<std::uint16_t>(DwgVersion::kAc1032);
    const bool dst_has_tail = static_cast<std::uint16_t>(target) >=
                              static_cast<std::uint16_t>(DwgVersion::kAc1032);
    if (dst_has_tail && !src_has_tail) {

        out.resize(out.size() + 6, 0);
    } else if (!dst_has_tail && src_has_tail && out.size() >= 6) {
        bool zeros = true;
        for (std::size_t i = out.size() - 6; i < out.size(); ++i) {
            if (out[i] != 0) zeros = false;
        }
        if (zeros) out.resize(out.size() - 6);
    }
    return out;
}

bool ReencodeTargetInfoSections(std::vector<BuildSection>& sections, DwgVersion source,
                               DwgVersion target, Diagnostics& diags, ConvertStats* stats) {
    const auto note = [stats](const std::string& text) {
        if (stats != nullptr) stats->notes.push_back(text);
    };
    for (auto& s : sections) {
        if (s.name == "AcDb:SummaryInfo") {
            auto conv = ReencodeSummaryInfo(s.content, source, target);
            if (!conv) {

                diags.Error("信息小节具名拒：AcDb:SummaryInfo 体 " +
                            std::to_string(s.content.size()) +
                            " 字节解析失败（源与目标串编码不同）");
                return false;
            }
            if (*conv != s.content) {
                note("AcDb:SummaryInfo 串编码按目标档重发（" + std::to_string(s.content.size()) +
                     " → " + std::to_string(conv->size()) + " 字节）");
                s.content = std::move(*conv);
                s.payloads.clear();
            }
        } else if (s.name == "AcDb:AppInfo") {
            auto conv = ReencodeAppInfo(s.content, source, target);
            if (!conv) {
                diags.Error("信息小节具名拒：AcDb:AppInfo 体 " +
                            std::to_string(s.content.size()) +
                            " 字节形状未识别（已尝试 R18 / 三块 / 无尾 / 尾 short2 / 尾 16B）");
                return false;
            }
            if (*conv != s.content) {
                note("AcDb:AppInfo 方言按目标档重发（" + std::to_string(s.content.size()) +
                     " → " + std::to_string(conv->size()) + " 字节）");
                s.content = std::move(*conv);
                s.payloads.clear();
            }
        } else if (s.name == "AcDb:AuxHeader") {
            auto conv = AdaptAuxHeader(s.content, source, target);
            if (conv != s.content) {
                note("AcDb:AuxHeader 尾巴按目标档重发（" + std::to_string(s.content.size()) +
                     " → " + std::to_string(conv.size()) + " 字节）");
                s.content = std::move(conv);
                s.payloads.clear();
            }
        }
    }
    return true;
}

}
