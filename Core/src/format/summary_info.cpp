#include "dwg/core/format/summary_info.hpp"

#include <cstddef>
#include <string>

namespace dwg::core::format {
namespace {

constexpr std::uint16_t kReplacementChar = 0xFFFD;

void AppendUtf8(std::string& out, std::uint32_t cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

std::string UnitsToUtf8(const std::vector<std::uint16_t>& units) {
    std::string out;
    for (std::size_t i = 0; i < units.size(); ++i) {
        const std::uint16_t u = units[i];
        if (u == 0) break;
        if (u >= 0xD800 && u <= 0xDBFF) {
            if (i + 1 < units.size() && units[i + 1] >= 0xDC00 && units[i + 1] <= 0xDFFF) {
                const std::uint32_t hi = static_cast<std::uint32_t>(u - 0xD800);
                const std::uint32_t lo = static_cast<std::uint32_t>(units[i + 1] - 0xDC00);
                AppendUtf8(out, 0x10000u + ((hi << 10) | lo));
                ++i;
            } else {
                AppendUtf8(out, kReplacementChar);
            }
        } else if (u >= 0xDC00 && u <= 0xDFFF) {
            AppendUtf8(out, kReplacementChar);
        } else {
            AppendUtf8(out, u);
        }
    }
    return out;
}

std::uint32_t GetU32(std::span<const std::uint8_t> d, std::size_t off) noexcept {
    return static_cast<std::uint32_t>(d[off]) |
           (static_cast<std::uint32_t>(d[off + 1]) << 8) |
           (static_cast<std::uint32_t>(d[off + 2]) << 16) |
           (static_cast<std::uint32_t>(d[off + 3]) << 24);
}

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

std::vector<std::uint16_t> Utf8ToUnits(const std::string& s) {
    std::vector<std::uint16_t> units;
    std::size_t i = 0;
    while (i < s.size()) {
        const auto b0 = static_cast<std::uint8_t>(s[i]);
        if (b0 == 0) break;
        std::uint32_t cp = 0;
        std::size_t len = 1;
        if (b0 < 0x80) {
            cp = b0;
        } else if ((b0 & 0xE0) == 0xC0) {
            cp = b0 & 0x1F;
            len = 2;
        } else if ((b0 & 0xF0) == 0xE0) {
            cp = b0 & 0x0F;
            len = 3;
        } else if ((b0 & 0xF8) == 0xF0) {
            cp = b0 & 0x07;
            len = 4;
        } else {
            units.push_back(kReplacementChar);
            ++i;
            continue;
        }
        bool ok = true;
        if (len > 1) {
            if (i + len > s.size()) {
                ok = false;
            } else {
                for (std::size_t k = 1; k < len; ++k) {
                    const auto b = static_cast<std::uint8_t>(s[i + k]);
                    if ((b & 0xC0) != 0x80) {
                        ok = false;
                        break;
                    }
                    cp = (cp << 6) | (b & 0x3F);
                }

                if (ok) {
                    if ((len == 2 && cp < 0x80) || (len == 3 && cp < 0x800) ||
                        (len == 4 && cp < 0x10000) || cp > 0x10FFFF ||
                        (cp >= 0xD800 && cp <= 0xDFFF)) {
                        ok = false;
                    }
                }
            }
        }
        if (!ok) {
            units.push_back(kReplacementChar);
            ++i;
            continue;
        }
        i += len;
        if (cp <= 0xFFFF) {
            units.push_back(static_cast<std::uint16_t>(cp));
        } else {
            cp -= 0x10000;
            units.push_back(static_cast<std::uint16_t>(0xD800 + (cp >> 10)));
            units.push_back(static_cast<std::uint16_t>(0xDC00 + (cp & 0x3FF)));
        }
    }
    return units;
}

std::uint16_t GetU16(std::span<const std::uint8_t> d, std::size_t off) noexcept {
    return static_cast<std::uint16_t>(d[off]) |
           static_cast<std::uint16_t>(static_cast<std::uint16_t>(d[off + 1]) << 8);
}

}

bool SummaryInfoUsesUtf16(DwgVersion version) noexcept {
    return static_cast<std::uint16_t>(version) >= static_cast<std::uint16_t>(DwgVersion::kAc1021);
}

std::optional<SummaryInfoRecord> ParseSummaryInfo(std::span<const std::uint8_t> content,
                                                  DwgVersion version) {
    if (content.empty()) return std::nullopt;
    const bool utf16 = SummaryInfoUsesUtf16(version);
    std::size_t pos = 0;

    const auto read_string = [&](std::string* out) -> bool {
        if (out == nullptr || pos + 2 > content.size()) return false;
        const std::size_t len = GetU16(content, pos);
        pos += 2;
        std::vector<std::uint16_t> units;
        if (utf16) {
            if (pos + len * 2 > content.size()) return false;
            units.reserve(len);
            for (std::size_t i = 0; i < len; ++i) {
                units.push_back(GetU16(content, pos + i * 2));
            }
            pos += len * 2;
        } else {
            if (pos + len > content.size()) return false;
            units.reserve(len);
            for (std::size_t i = 0; i < len; ++i) {
                units.push_back(Cp1252ToUnit(content[pos + i]));
            }
            pos += len;
        }
        while (!units.empty() && units.back() == 0) units.pop_back();
        *out = UnitsToUtf8(units);
        return true;
    };

    SummaryInfoRecord rec;
    if (!read_string(&rec.title) || !read_string(&rec.subject) ||
        !read_string(&rec.author) || !read_string(&rec.keywords) ||
        !read_string(&rec.comments) || !read_string(&rec.last_saved_by) ||
        !read_string(&rec.revision_number) || !read_string(&rec.hyperlink_base)) {
        return std::nullopt;
    }
    if (pos + 8 + 16 + 2 + 8 > content.size()) return std::nullopt;
    rec.revision = GetU32(content, pos);
    rec.total_editing_time_ms = GetU32(content, pos + 4);
    pos += 8;
    rec.created_julian_day = GetU32(content, pos);
    rec.created_ms = GetU32(content, pos + 4);
    rec.modified_julian_day = GetU32(content, pos + 8);
    rec.modified_ms = GetU32(content, pos + 12);
    pos += 16;
    const std::size_t nprops = GetU16(content, pos);
    pos += 2;
    if (nprops > 4096) return std::nullopt;
    rec.custom_properties.reserve(nprops);
    for (std::size_t i = 0; i < nprops; ++i) {
        std::string name;
        std::string value;
        if (!read_string(&name) || !read_string(&value)) return std::nullopt;
        rec.custom_properties.emplace_back(std::move(name), std::move(value));
    }

    if (pos + 8 > content.size()) return std::nullopt;
    rec.trailer0 = GetU32(content, pos);
    rec.trailer1 = GetU32(content, pos + 4);
    return rec;
}

std::optional<std::vector<std::uint8_t>> EncodeSummaryInfo(const SummaryInfoRecord& record,
                                                           DwgVersion version) {
    if (record.custom_properties.size() > 4096) return std::nullopt;
    const bool utf16 = SummaryInfoUsesUtf16(version);
    std::vector<std::uint8_t> out;
    const auto put_u16 = [&out](std::uint16_t v) {
        out.push_back(static_cast<std::uint8_t>(v & 0xFF));
        out.push_back(static_cast<std::uint8_t>(v >> 8));
    };
    const auto put_u32 = [&out](std::uint32_t v) {
        out.push_back(static_cast<std::uint8_t>(v & 0xFF));
        out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
        out.push_back(static_cast<std::uint8_t>((v >> 16) & 0xFF));
        out.push_back(static_cast<std::uint8_t>((v >> 24) & 0xFF));
    };
    const auto put_string = [&](const std::string& s) -> bool {
        const auto units = Utf8ToUnits(s);
        const std::size_t total = units.size() + 1;
        if (total > 0xFFFFu) return false;
        put_u16(static_cast<std::uint16_t>(total));
        if (utf16) {
            for (const auto u : units) {
                out.push_back(static_cast<std::uint8_t>(u & 0xFF));
                out.push_back(static_cast<std::uint8_t>(u >> 8));
            }
            out.push_back(0);
            out.push_back(0);
        } else {
            for (const auto u : units) out.push_back(UnitToCp1252(u));
            out.push_back(0);
        }
        return true;
    };
    const std::string* strings[8] = {
        &record.title,      &record.subject, &record.author,           &record.keywords,
        &record.comments,   &record.last_saved_by, &record.revision_number,
        &record.hyperlink_base};
    for (const std::string* s : strings) {
        if (!put_string(*s)) return std::nullopt;
    }
    put_u32(record.revision);
    put_u32(record.total_editing_time_ms);
    put_u32(record.created_julian_day);
    put_u32(record.created_ms);
    put_u32(record.modified_julian_day);
    put_u32(record.modified_ms);
    put_u16(static_cast<std::uint16_t>(record.custom_properties.size()));
    for (const auto& kv : record.custom_properties) {
        if (!put_string(kv.first) || !put_string(kv.second)) return std::nullopt;
    }
    put_u32(record.trailer0);
    put_u32(record.trailer1);

    const auto reread = ParseSummaryInfo(out, version);
    if (!reread.has_value()) return std::nullopt;
    if (reread->revision != record.revision ||
        reread->total_editing_time_ms != record.total_editing_time_ms ||
        reread->created_julian_day != record.created_julian_day ||
        reread->created_ms != record.created_ms ||
        reread->modified_julian_day != record.modified_julian_day ||
        reread->modified_ms != record.modified_ms ||
        reread->custom_properties.size() != record.custom_properties.size() ||
        reread->trailer0 != record.trailer0 || reread->trailer1 != record.trailer1) {
        return std::nullopt;
    }
    return out;
}

std::optional<std::vector<std::uint8_t>> ReencodeSummaryInfo(
    std::span<const std::uint8_t> content, DwgVersion source, DwgVersion target) {
    if (content.empty() || SummaryInfoUsesUtf16(source) == SummaryInfoUsesUtf16(target)) {
        return std::vector<std::uint8_t>(content.begin(), content.end());
    }
    const bool from_utf16 = SummaryInfoUsesUtf16(source);
    const bool to_utf16 = SummaryInfoUsesUtf16(target);

    std::vector<std::uint8_t> out;
    std::size_t pos = 0;

    const auto copy_fixed = [&](std::size_t n) -> bool {
        if (pos + n > content.size()) return false;
        out.insert(out.end(), content.begin() + static_cast<std::ptrdiff_t>(pos),
                   content.begin() + static_cast<std::ptrdiff_t>(pos + n));
        pos += n;
        return true;
    };

    const auto move_string = [&]() -> bool {
        if (pos + 2 > content.size()) return false;
        const std::size_t len = GetU16(content, pos);
        pos += 2;
        std::vector<std::uint16_t> units;
        if (from_utf16) {
            if (pos + len * 2 > content.size()) return false;
            units.reserve(len);
            for (std::size_t i = 0; i < len; ++i) units.push_back(GetU16(content, pos + i * 2));
            pos += len * 2;
        } else {
            if (pos + len > content.size()) return false;
            units.reserve(len);
            for (std::size_t i = 0; i < len; ++i) units.push_back(Cp1252ToUnit(content[pos + i]));
            pos += len;
        }
        while (!units.empty() && units.back() == 0) units.pop_back();
        const auto count = static_cast<std::uint16_t>(units.size());
        if (to_utf16) {
            const auto total = static_cast<std::uint16_t>(count + 1);
            out.push_back(static_cast<std::uint8_t>(total & 0xFF));
            out.push_back(static_cast<std::uint8_t>(total >> 8));
            for (const auto u : units) {
                out.push_back(static_cast<std::uint8_t>(u & 0xFF));
                out.push_back(static_cast<std::uint8_t>(u >> 8));
            }
            out.push_back(0);
            out.push_back(0);
        } else {
            const auto total = static_cast<std::uint16_t>(count + 1);
            out.push_back(static_cast<std::uint8_t>(total & 0xFF));
            out.push_back(static_cast<std::uint8_t>(total >> 8));
            for (const auto u : units) out.push_back(UnitToCp1252(u));
            out.push_back(0);
        }
        return true;
    };

    for (int i = 0; i < 8; ++i) {
        if (!move_string()) return std::nullopt;
    }
    if (!copy_fixed(8)) return std::nullopt;
    if (!copy_fixed(16)) return std::nullopt;
    if (pos + 2 > content.size()) return std::nullopt;
    const auto nprops = GetU16(content, pos);
    if (!copy_fixed(2)) return std::nullopt;
    for (std::size_t i = 0; i < static_cast<std::size_t>(nprops); ++i) {
        if (!move_string() || !move_string()) return std::nullopt;
    }
    if (!copy_fixed(8)) return std::nullopt;
    return out;
}

}
