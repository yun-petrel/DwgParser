#include "dwg/core/format/system_probe.hpp"

#include <algorithm>
#include <array>
#include <string_view>

#include "dwg/core/compression/rs_decoder.hpp"

namespace dwg::core::format {
namespace {

std::uint32_t ReadU32(std::span<const std::uint8_t> d, std::size_t o) noexcept {
    if (o + 4 > d.size()) return 0;
    return static_cast<std::uint32_t>(d[o]) | (static_cast<std::uint32_t>(d[o + 1]) << 8) |
           (static_cast<std::uint32_t>(d[o + 2]) << 16) |
           (static_cast<std::uint32_t>(d[o + 3]) << 24);
}

std::uint64_t ReadU64(std::span<const std::uint8_t> d, std::size_t o) noexcept {
    if (o + 8 > d.size()) return 0;
    return static_cast<std::uint64_t>(ReadU32(d, o)) |
           (static_cast<std::uint64_t>(ReadU32(d, o + 4)) << 32);
}

std::uint16_t ReadU16(std::span<const std::uint8_t> d, std::size_t o) noexcept {
    if (o + 2 > d.size()) return 0;
    return static_cast<std::uint16_t>(d[o] | (d[o + 1] << 8));
}

constexpr std::array<std::string_view, 13> kKnownSections{
    "AcDb:Header",      "AcDb:Classes",     "AcDb:Handles",
    "AcDb:AcDbObjects", "AcDb:ObjFreeSpace", "AcDb:Template",
    "AcDb:AuxHeader",   "AcDb:AppInfo",     "AcDb:Preview",
    "AcDb:FileDepList", "AcDb:RevHistory",  "AcDb:SummaryInfo",
    "AcDb:AcDsPrototype_1b",
};

std::string CanonicalName(std::string_view short_name) {
    for (const auto k : kKnownSections) {
        if (k.size() < short_name.size()) continue;
        if (k.compare(k.size() - short_name.size(), short_name.size(), short_name) == 0) {
            return std::string(k);
        }
    }
    return std::string(short_name);
}

bool ReadNameSmart(std::span<const std::uint8_t> d, std::size_t& pos, std::string& out) {
    if (pos + 2 > d.size()) return false;
    const std::uint16_t len = ReadU16(d, pos);
    if (len == 0 || len > 64 || pos + 2 + len > d.size()) return false;
    std::string name;
    name.reserve(len);
    for (std::size_t i = 0; i < len; ++i) {
        const std::uint8_t c = d[pos + 2 + i];
        if (c < 0x20 || c > 0x7E) return false;
        name.push_back(static_cast<char>(c));
    }
    pos += 2 + len;
    out = std::move(name);
    return true;
}

}

std::vector<Section> ProbeSectionsFromSystemArea(std::span<const std::uint8_t> file,
                                                 std::uint32_t system_area_address,
                                                 Diagnostics& diags) {
    std::vector<Section> sections;
    const auto addr = static_cast<std::size_t>(system_area_address);
    if (system_area_address == 0 || addr >= file.size() || file.size() - addr < 12) {
        diags.Warn("系统区指针无效", system_area_address);
        return sections;
    }

    const std::uint32_t comp_size = ReadU32(file, addr);
    const std::uint32_t decomp_size = ReadU32(file, addr + 4);
    const std::uint32_t marker = ReadU32(file, addr + 8);
    const bool is_compressed = marker == 0x41100000u;

    if (comp_size == 0 || comp_size > file.size() - addr || decomp_size == 0 ||
        decomp_size > static_cast<std::uint32_t>(compression::kMaxReasonableSize)) {
        diags.Warn("系统区尺寸不合理（comp=" + std::to_string(comp_size) +
                       " decomp=" + std::to_string(decomp_size) + "）",
                   addr);
        return sections;
    }

    const std::size_t header_skip = is_compressed ? 0x14 : 0x08;
    const std::size_t payload_off = addr + header_skip;
    if (payload_off >= file.size()) {
        diags.Warn("系统区载荷越界", payload_off);
        return sections;
    }
    const std::size_t payload_len =
        std::min<std::size_t>(comp_size, file.size() - payload_off);

    std::vector<std::uint8_t> map_data;
    if (is_compressed) {
        const auto decoded = compression::TryDecompress(
            file.subspan(payload_off, payload_len),
            std::min<std::size_t>(decomp_size, static_cast<std::size_t>(compression::kMaxReasonableSize)));
        if (!decoded) {
            diags.Warn("系统区解压失败；退回压缩块探测。", payload_off);
            return sections;
        }
        map_data = *decoded;
    } else {
        map_data.assign(file.begin() + static_cast<std::ptrdiff_t>(payload_off),
                        file.begin() + static_cast<std::ptrdiff_t>(payload_off + payload_len));
    }

    if (map_data.size() < 16) {
        diags.Warn("系统区载荷过短");
        return sections;
    }

    const std::uint32_t page_count = ReadU32(map_data, 0);
    if (page_count == 0 || page_count > 100000) {
        diags.Warn("系统区页数不合理（" + std::to_string(page_count) + "）");
        return sections;
    }
    std::size_t pos = 16;
    struct PageRef {
        std::uint32_t id;
        std::uint32_t size;
        std::uint32_t uncompressed;
        std::uint64_t offset;
    };
    std::vector<PageRef> pages;
    pages.reserve(std::min<std::uint32_t>(page_count, 4096));
    for (std::uint32_t i = 0; i < page_count && pos + 20 <= map_data.size(); ++i) {
        PageRef p{};
        p.id = ReadU32(map_data, pos);
        p.size = ReadU32(map_data, pos + 4);
        p.uncompressed = ReadU32(map_data, pos + 8);
        p.offset = ReadU64(map_data, pos + 12);
        pos += 20;
        if (pos + 8 <= map_data.size()) pos += 8;
        pages.push_back(p);
    }

    while (pos + 24 <= map_data.size()) {
        const std::size_t rec_start = pos;
        const std::uint32_t size = ReadU32(map_data, pos);
        const std::uint32_t decomp = ReadU32(map_data, pos + 4);
        const std::uint32_t count1 = ReadU32(map_data, pos + 8);

        const bool compressed = count1 != 2;
        if (size == 0xFFFFFFFFu || decomp == 0xFFFFFFFFu) break;
        pos += 16;

        std::string name;
        if (!ReadNameSmart(map_data, pos, name)) {

            pos = rec_start + 4;
            continue;
        }
        sections.emplace_back(CanonicalName(name), 0, size, decomp, compressed);
    }

    if (sections.empty()) {
        diags.Warn("系统区未解出任何节记录", addr);
    } else {
        diags.Info("系统区兜底解出 " + std::to_string(sections.size()) + " 条节记录", addr);
    }
    return sections;
}

}
