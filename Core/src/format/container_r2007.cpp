#include "dwg/core/format/container_r2007.hpp"

#include <algorithm>
#include <cstring>

#include "dwg/core/compression/crc64_ac21.hpp"
#include "dwg/core/compression/lz77_ac21.hpp"
#include "dwg/core/compression/rs_decoder.hpp"
#include "dwg/core/compression/rs_interleave.hpp"

namespace dwg::core::format {
namespace {

constexpr std::size_t kCheckBlockSize = 32;

constexpr std::uint64_t kSystemMapMaxPageSpan = 0x100000000ULL;
constexpr std::int64_t kSystemMapMaxPageId = 1LL << 24;

std::uint64_t U64(std::span<const std::uint8_t> d, std::size_t o) noexcept {
    if (o + 8 > d.size()) return 0;
    std::uint64_t v = 0;
    for (int i = 7; i >= 0; --i) v = (v << 8) | d[o + static_cast<std::size_t>(i)];
    return v;
}

std::int64_t I64(std::span<const std::uint8_t> d, std::size_t o) noexcept {
    return static_cast<std::int64_t>(U64(d, o));
}

std::int32_t I32(std::span<const std::uint8_t> d, std::size_t o) noexcept {
    if (o + 4 > d.size()) return 0;
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(d[o]) |
                                     (static_cast<std::uint32_t>(d[o + 1]) << 8) |
                                     (static_cast<std::uint32_t>(d[o + 2]) << 16) |
                                     (static_cast<std::uint32_t>(d[o + 3]) << 24));
}

std::string Utf16ToUtf8(std::span<const std::uint8_t> d, std::size_t off, std::size_t bytes) {
    std::string out;
    out.reserve(bytes / 2);
    for (std::size_t i = 0; i + 1 < bytes; i += 2) {
        const std::uint16_t c = static_cast<std::uint16_t>(d[off + i] | (d[off + i + 1] << 8));
        if (c == 0) continue;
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
    return out;
}

bool PagesMapStructure(std::span<const std::uint8_t> data,
                       const detail::R2007SystemMapExpect& expect) noexcept {
    if (data.empty() || data.size() % 16 != 0) return false;
    const std::uint64_t count = data.size() / 16;
    if (expect.pages_amount != 0 && count != expect.pages_amount) return false;
    std::uint64_t sum = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const std::int64_t size = I64(data, i * 16);
        const std::int64_t id = I64(data, i * 16 + 8);
        if (size < 0 || static_cast<std::uint64_t>(size) > kSystemMapMaxPageSpan) return false;
        if (id > kSystemMapMaxPageId || id < -kSystemMapMaxPageId) return false;
        sum += static_cast<std::uint64_t>(size);
        if (sum > kSystemMapMaxPageSpan * 4) return false;
    }
    if (expect.data_span != 0 && sum != expect.data_span) return false;
    return true;
}

bool SectionNameUnitsValid(std::span<const std::uint8_t> units) noexcept {
    if (units.size() < 2 || (units.size() & 1) != 0) return false;
    for (std::size_t i = 0; i + 1 < units.size(); i += 2) {
        const std::uint16_t c = static_cast<std::uint16_t>(units[i] | (units[i + 1] << 8));
        if (c == 0) return i + 2 == units.size();
        if (c < 0x20 || c > 0x7E) return false;
    }
    return true;
}

bool SectionsMapStructure(std::span<const std::uint8_t> data) noexcept {
    if (data.size() < 64) return false;
    std::size_t q = 0;
    while (q + 64 <= data.size()) {
        const std::uint64_t data_size = U64(data, q);
        const std::uint64_t max_size = U64(data, q + 8);
        const std::uint64_t name_len = U64(data, q + 32);
        const std::uint64_t encoded = U64(data, q + 48);
        const std::uint64_t num_pages = U64(data, q + 56);
        if (name_len == 0) {
            return data_size == 0 && max_size == 0xF800 && encoded == 4 && num_pages == 0 &&
                   q + 64 == data.size();
        }
        if ((name_len & 1) != 0 || name_len < 2 || name_len > 96) return false;
        if (num_pages > 0x10000) return false;
        const std::uint64_t name_end = q + 64 + name_len;
        const std::uint64_t record_end = name_end + num_pages * 56;
        if (record_end > data.size()) return false;
        if (!SectionNameUnitsValid(data.subspan(q + 64, name_len))) return false;
        if (max_size == 0 || max_size > 0x1000000) return false;
        if (data_size > static_cast<std::uint64_t>(compression::kMaxReasonableSize)) return false;
        q = static_cast<std::size_t>(record_end);
    }
    return false;
}

std::optional<std::vector<std::uint8_t>> ReadSystemPage(
    std::span<const std::uint8_t> file, std::uint64_t addr, std::int64_t size_comp,
    std::int64_t size_uncomp, std::int64_t correction, std::uint64_t expected_crc_uncomp,
    std::string_view what, const detail::R2007SystemMapExpect& expect, Diagnostics& diags) {
    if (size_comp <= 0 || size_uncomp <= 0 || size_uncomp > compression::kMaxReasonableSize) {
        diags.Warn(std::string(what) + " 尺寸非法（comp=" + std::to_string(size_comp) +
                   " uncomp=" + std::to_string(size_uncomp) + "）");
        return std::nullopt;
    }
    if (correction < 1) correction = 1;

    constexpr std::uint64_t kMaxBlocks = 0x100000ULL;
    const std::uint64_t data_bytes = static_cast<std::uint64_t>(compression::kRsSystem.data_bytes);
    const std::uint64_t comp = static_cast<std::uint64_t>(size_comp);
    const std::uint64_t corr = static_cast<std::uint64_t>(correction);
    const std::uint64_t max_pesize = kMaxBlocks * data_bytes;
    const std::uint64_t aligned = (comp + 7ULL) & ~7ULL;
    if (aligned == 0 || aligned > max_pesize / corr) {
        diags.Warn(std::string(what) + " RS 盘上尺寸超界");
        return std::nullopt;
    }
    const std::uint64_t pesize = aligned * corr;
    const std::uint64_t blocks = (pesize + data_bytes - 1) / data_bytes;
    if (blocks == 0 || blocks > kMaxBlocks) {
        diags.Warn(std::string(what) + " RS 块数异常（" + std::to_string(blocks) + "）");
        return std::nullopt;
    }
    const std::uint64_t disk_size =
        (blocks * static_cast<std::uint64_t>(compression::kRsSystem.parity_total) + 7ULL) & ~7ULL;
    if (addr > file.size() || disk_size > file.size() - addr) {
        diags.Warn(std::string(what) + " 盘上范围越界", addr);
        return std::nullopt;
    }

    const auto region = compression::DeinterleaveRs(file, static_cast<std::size_t>(addr),
                                                    static_cast<std::uint32_t>(blocks),
                                                    compression::kRsSystem);

    bool heuristic_used = false;
    if (auto decoded = detail::DecodeR2007SystemPage(region, comp,
                                                     static_cast<std::uint64_t>(size_uncomp),
                                                     expect, expected_crc_uncomp, &heuristic_used);
        decoded) {

        if (heuristic_used) {
            diags.Warn(std::string(what) + " 无 CRC 且未过结构校验，按启发式采纳（非权威）");
        }
        return decoded;
    }

    if (expected_crc_uncomp != 0) {

        diags.Warn(std::string(what) + " 解压失败（CRC 不符 expected=" +
                   std::to_string(expected_crc_uncomp) + "）");
        return std::nullopt;
    }
    diags.Warn(std::string(what) + " 解压失败（comp=" + std::to_string(size_comp) +
               " uncomp=" + std::to_string(size_uncomp) + "）");
    return std::nullopt;
}

}

bool detail::R2007SystemMapStructure(std::span<const std::uint8_t> data,
                                    const R2007SystemMapExpect& expect) noexcept {
    if (data.empty()) return false;
    if (expect.kind == R2007SystemMapKind::kPagesMap) return PagesMapStructure(data, expect);
    return SectionsMapStructure(data);
}

std::optional<std::vector<std::uint8_t>> detail::DecodeR2007SystemPage(
    std::span<const std::uint8_t> region, std::uint64_t size_comp,
    std::uint64_t size_uncomp, const R2007SystemMapExpect& expect,
    std::uint64_t expected_crc_uncomp, bool* heuristic_used) {
    if (heuristic_used) *heuristic_used = false;
    struct Candidate {
        std::vector<std::uint8_t> output;
        bool heuristic = false;
        bool structured = false;
    };
    std::vector<Candidate> decoded;

    const auto crc_matches = [expected_crc_uncomp](const std::vector<std::uint8_t>& out,
                                                   std::uint64_t size) {
        if (expected_crc_uncomp == 0) return false;
        return compression::MirroredCrc64(0, static_cast<std::uint32_t>(size), out) ==
               expected_crc_uncomp;
    };
    for (const std::size_t prefix : {kCheckBlockSize, std::size_t{0}}) {
        if (region.size() <= prefix) continue;
        const std::size_t avail = static_cast<std::size_t>(
            std::min<std::uint64_t>(size_comp, region.size() - prefix));
        if (avail == 0) continue;
        const auto payload = region.subspan(prefix, avail);
        if (const auto r = compression::DecompressAc21(
                payload, static_cast<std::size_t>(size_uncomp));
            r && r->output.size() == static_cast<std::size_t>(size_uncomp)) {
            if (crc_matches(r->output, size_uncomp)) return r->output;
            std::size_t nonzero = 0;
            for (const auto b : r->output) if (b != 0) ++nonzero;
            Candidate cand;
            cand.heuristic = nonzero > r->output.size() / 16;
            cand.structured = R2007SystemMapStructure(r->output, expect);
            cand.output = r->output;
            if (cand.heuristic || cand.structured) decoded.push_back(std::move(cand));
        }

        if (avail >= static_cast<std::size_t>(size_uncomp)) {
            std::vector<std::uint8_t> raw(payload.begin(),
                                          payload.begin() + static_cast<std::ptrdiff_t>(
                                                                size_uncomp));
            if (crc_matches(raw, size_uncomp)) return raw;
            if (R2007SystemMapStructure(raw, expect)) {
                Candidate cand;
                cand.structured = true;
                cand.output = std::move(raw);
                decoded.push_back(std::move(cand));
            }
        }
    }

    if (expected_crc_uncomp != 0) return std::nullopt;

    for (const auto& c : decoded) {
        if (c.structured) return c.output;
    }
    for (const auto& c : decoded) {
        if (c.heuristic) {

            if (heuristic_used) *heuristic_used = true;
            return c.output;
        }
    }
    return std::nullopt;
}

std::optional<detail::RsDataPageLayout> detail::RsDataPageLayoutOf(std::uint64_t comp) noexcept {

    constexpr std::uint64_t kMaxBlocks = 0x100000ULL;
    const std::uint64_t data_bytes = static_cast<std::uint64_t>(compression::kRsData.data_bytes);
    const std::uint64_t pesize = (comp + 7ULL) & ~7ULL;
    if (pesize == 0 || pesize > kMaxBlocks * data_bytes) return std::nullopt;
    const std::uint64_t blocks = (pesize + data_bytes - 1) / data_bytes;
    if (blocks == 0 || blocks > kMaxBlocks) return std::nullopt;
    RsDataPageLayout out;
    out.blocks = static_cast<std::uint32_t>(blocks);
    out.disk_size =
        (blocks * static_cast<std::uint64_t>(compression::kRsData.parity_total) + 31ULL) & ~31ULL;
    return out;
}

std::optional<ContainerR2007> ContainerR2007::TryParse(std::span<const std::uint8_t> file,
                                                       Diagnostics& diags) {
    ContainerR2007 c;
    if (!c.ReadHeader(file, diags)) return std::nullopt;
    if (!c.ReadPagesMap(file, diags)) return std::nullopt;
    if (!c.ReadSectionsMap(file, diags)) return std::nullopt;
    return c;
}

bool ContainerR2007::ReadHeader(std::span<const std::uint8_t> file, Diagnostics& diags) {
    if (file.size() < kR2007DataAreaStart + kCheckBlockSize) {
        diags.Warn("文件过小，不足以容纳 R2007 容器");
        return false;
    }

    const auto pedata = compression::DeinterleaveRs(file, 0x80, 3, compression::kRsSystem);
    if (pedata.size() < kCheckBlockSize + 3) {
        diags.Warn("节头部 RS 载荷过短");
        return false;
    }

    const std::int32_t compr_len = I32(pedata, 0x18);
    std::vector<std::uint8_t> fields;
    if (compr_len < 0) {

        const std::int64_t raw_len = -static_cast<std::int64_t>(compr_len);
        const std::size_t need = kCheckBlockSize + static_cast<std::size_t>(raw_len);
        if (need > pedata.size()) {
            diags.Warn("节头部原样载荷越界");
            return false;
        }
        fields.assign(pedata.begin(), pedata.begin() + static_cast<std::ptrdiff_t>(need));
    } else {
        const std::size_t avail = std::min<std::size_t>(static_cast<std::size_t>(compr_len),
                                                        pedata.size() - kCheckBlockSize);
        const auto payload =
            std::span<const std::uint8_t>(pedata).subspan(kCheckBlockSize, avail);
        const auto r = compression::DecompressAc21(payload, kR2007HeaderFieldsSize);
        if (!r) {
            diags.Warn("节头部 LZ77-AC21 解压失败");
            return false;
        }
        fields = r->output;
    }

    if (fields.size() < kR2007HeaderFieldsSize) {
        diags.Warn("节头部字段不足 0x110 字节");
        return false;
    }

    header_.header_size = U64(fields, 0x00);
    header_.file_size = U64(fields, 0x08);
    header_.pages_map_correction = U64(fields, 0x18);
    header_.pages_map_offset = U64(fields, 0x38);
    header_.pages_map_id = U64(fields, 0x40);
    header_.header2_offset = U64(fields, 0x48);
    header_.pages_map_size_comp = U64(fields, 0x50);
    header_.pages_map_size_uncomp = U64(fields, 0x58);

    header_.pages_map_crc_uncomp = U64(fields, 0x80);
    header_.sections_map_crc_uncomp = U64(fields, 0xA8);
    header_.pages_amount = U64(fields, 0x60);
    header_.pages_max_id = U64(fields, 0x68);
    header_.num_sections = U64(fields, 0xA0);
    header_.sections_map_size_comp = U64(fields, 0xB0);
    header_.sections_map_id = U64(fields, 0xC0);
    header_.sections_map_size_uncomp = U64(fields, 0xC8);
    header_.sections_map_correction = U64(fields, 0xD8);
    header_.stream_version = U64(fields, 0xE8);
    header_.crc_seed = U64(fields, 0xF0);
    header_.crc_seed_encoded = U64(fields, 0xF8);
    header_.random_seed = U64(fields, 0x100);
    header_.header_crc = U64(fields, 0x108);

    if (header_.header_size != 0x70) {
        diags.Warn("节头部 header_size 非 0x70，容器判定失败");
        return false;
    }
    return true;
}

bool ContainerR2007::ReadPagesMap(std::span<const std::uint8_t> file, Diagnostics& diags) {
    const std::uint64_t addr = kR2007DataAreaStart + header_.pages_map_offset;
    detail::R2007SystemMapExpect expect;
    expect.kind = detail::R2007SystemMapKind::kPagesMap;
    expect.pages_amount = header_.pages_amount;
    expect.data_span = header_.header2_offset;
    const auto map_data = ReadSystemPage(file, addr,
                                         static_cast<std::int64_t>(header_.pages_map_size_comp),
                                         static_cast<std::int64_t>(header_.pages_map_size_uncomp),
                                         static_cast<std::int64_t>(header_.pages_map_correction),
                                         header_.pages_map_crc_uncomp, "页表", expect, diags);
    if (!map_data) return false;

    std::uint64_t acc = kR2007DataAreaStart;
    std::size_t q = 0;
    while (q + 16 <= map_data->size()) {
        const std::int64_t size = I64(*map_data, q);
        const std::int64_t number = I64(*map_data, q + 8);
        q += 16;
        pages_.push_back(R2007PageEntry{number, size, acc});

        acc += static_cast<std::uint64_t>(size > 0 ? size : 0);
    }

    if (q < map_data->size()) {
        diags.Warn("R2007: 页表尾部有 " + std::to_string(map_data->size() - q) + " 字节未解析");
    }
    if (pages_.empty()) {
        diags.Warn("R2007: 页表为空");
        return false;
    }
    return true;
}

bool ContainerR2007::ReadSectionsMap(std::span<const std::uint8_t> file, Diagnostics& diags) {
    std::uint64_t addr = 0;
    if (!TryGetPageAddress(static_cast<std::int64_t>(header_.sections_map_id), addr)) {
        diags.Warn("R2007: 页表中找不到节目录页");
        return false;
    }
    detail::R2007SystemMapExpect expect;
    expect.kind = detail::R2007SystemMapKind::kSectionsMap;
    const auto map_data =
        ReadSystemPage(file, addr, static_cast<std::int64_t>(header_.sections_map_size_comp),
                       static_cast<std::int64_t>(header_.sections_map_size_uncomp),
static_cast<std::int64_t>(header_.sections_map_correction),
                       header_.sections_map_crc_uncomp, "节目录", expect, diags);
    if (!map_data) return false;

    const std::size_t limit = header_.num_sections > 1
                                  ? static_cast<std::size_t>(header_.num_sections - 1)
                                  : static_cast<std::size_t>(header_.num_sections);
    std::size_t q = 0;
    bool terminated = false;
    while (sections_.size() < limit && q + 64 <= map_data->size()) {
        R2007SectionEntry s;
        s.data_size = I64(*map_data, q);
        s.max_size = I64(*map_data, q + 8);
        s.encrypted = I64(*map_data, q + 16);
        s.hashcode = I64(*map_data, q + 24);
        const std::int64_t name_len = I64(*map_data, q + 32);
        s.unknown = I64(*map_data, q + 40);
        s.encoded = I64(*map_data, q + 48);
        const std::int64_t num_pages = I64(*map_data, q + 56);
        q += 64;

        if (name_len == 0) {
            const bool terminator =
                s.data_size == 0 && s.max_size == 0xF800 && s.encoded == 4 && num_pages == 0;
            if (terminator) {
                terminated = true;
                break;
            }
            diags.Error("R2007: 节目录记录损坏（name_len=0 但非 terminator 形制，偏移 " +
                        std::to_string(q - 64) + "）");
            return false;
        }
        if (name_len < 0 || (name_len & 1) != 0 || name_len > 48 ||
            q + static_cast<std::size_t>(name_len) > map_data->size()) {
            diags.Error("R2007: 节目录记录损坏（name_len=" + std::to_string(name_len) + " 偏移 " +
                        std::to_string(q - 64) + "）");
            return false;
        }
        s.name = Utf16ToUtf8(*map_data, q, static_cast<std::size_t>(name_len));
        while (!s.name.empty() && s.name.back() == '\0') s.name.pop_back();
        q += static_cast<std::size_t>(name_len);

        if (num_pages < 0 || num_pages > 0x10000 ||
            q + static_cast<std::size_t>(num_pages) * 56 > map_data->size()) {
            diags.Error("R2007: 节目录节 " + s.name + " 页记录损坏（num_pages=" +
                        std::to_string(num_pages) + "）");
            return false;
        }
        for (std::int64_t j = 0; j < num_pages; ++j) {
            R2007SectionPage p;
            p.offset = U64(*map_data, q);
            p.size = U64(*map_data, q + 8);
            p.number = I64(*map_data, q + 16);
            p.uncomp_size = U64(*map_data, q + 24);
            p.comp_size = U64(*map_data, q + 32);

            p.checksum = static_cast<std::uint32_t>(U64(*map_data, q + 40));
            p.crc = U64(*map_data, q + 48);
            q += 56;
            s.pages.push_back(p);
        }
        sections_.push_back(std::move(s));
    }

    if (sections_.size() < limit) {
        if (terminated) {
            diags.Warn("R2007: 节目录 terminator 提前结束（已读 " + std::to_string(sections_.size()) +
                       " / 应有 " + std::to_string(limit) + " 条）");
        } else {
            diags.Error("R2007: 节目录条目不足（已读 " + std::to_string(sections_.size()) +
                        " / 应有 " + std::to_string(limit) + " 条）");
            return false;
        }
    }
    if (sections_.empty()) {
        diags.Warn("R2007: 节目录为空");
        return false;
    }
    return true;
}

bool ContainerR2007::TryGetPageAddress(std::int64_t number, std::uint64_t& address) const noexcept {
    for (const auto& e : pages_) {

        if (e.number == number ||
            (number < 0 && static_cast<std::uint64_t>(e.number) ==
                               0ULL - static_cast<std::uint64_t>(number))) {
            address = e.address;
            return true;
        }
    }
    address = 0;
    return false;
}

std::optional<Section> ContainerR2007::ReadSection(std::span<const std::uint8_t> file,
                                                   std::string_view name,
                                                   Diagnostics& diags) const {

    const R2007SectionEntry* sec = nullptr;
    for (const auto& s : sections_) {
        if (s.name.size() != name.size()) continue;
        bool same = true;
        for (std::size_t i = 0; i < name.size(); ++i) {
            char a = s.name[i];
            char b = name[i];
            if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
            if (a != b) {
                same = false;
                break;
            }
        }
        if (same) {
            sec = &s;
            break;
        }
    }
    if (sec == nullptr) return std::nullopt;

    std::uint64_t need = sec->data_size > 0 ? static_cast<std::uint64_t>(sec->data_size) : 0;
    for (const auto& p : sec->pages) {
        if (p.offset > static_cast<std::uint64_t>(compression::kMaxReasonableSize) ||
            p.uncomp_size > static_cast<std::uint64_t>(compression::kMaxReasonableSize) ||
            p.comp_size > static_cast<std::uint64_t>(compression::kMaxReasonableSize) ||
            p.size > static_cast<std::uint64_t>(compression::kMaxReasonableSize)) {
            diags.Error("R2007: 节 " + sec->name + " 第 " + std::to_string(p.number) +
                        " 页偏移/尺寸越界");
            return std::nullopt;
        }
        need = std::max(need, p.offset + p.uncomp_size);
    }
    if (need == 0 || need > static_cast<std::uint64_t>(compression::kMaxReasonableSize)) {
        diags.Error("R2007: 节 " + sec->name + " 声明长度非法（need=" + std::to_string(need) + "）");
        return std::nullopt;
    }

    std::vector<std::uint8_t> buffer(static_cast<std::size_t>(need), 0);
    bool any = false;
    bool failed = false;

    for (const auto& p : sec->pages) {
        const std::string where =
            "R2007: 节 " + sec->name + " 第 " + std::to_string(p.number) + " 页 ";
        std::uint64_t addr = 0;
        if (!TryGetPageAddress(p.number, addr)) {
            diags.Error(where + "页号在页表中找不到，跳过该页");
            failed = true;
            continue;
        }
        if (addr > file.size()) {
            diags.Error(where + "盘上地址越界（addr=" + std::to_string(addr) + "，文件长 " +
                        std::to_string(file.size()) + "），跳过该页");
            failed = true;
            continue;
        }

        const std::size_t want = static_cast<std::size_t>(
            std::min<std::uint64_t>(p.uncomp_size, compression::kMaxReasonableSize));
        if (want == 0) continue;

        const std::int64_t comp = static_cast<std::int64_t>(p.comp_size);
        if (comp <= 0) {
            diags.Error(where + "页压缩尺寸非法（comp_size=" + std::to_string(p.comp_size) +
                        "），跳过该页");
            failed = true;
            continue;
        }

        std::vector<std::uint8_t> payload;
        std::vector<std::size_t> prefixes;
        if (sec->encoded == 4) {

            const auto layout = detail::RsDataPageLayoutOf(
                static_cast<std::uint64_t>(comp));
            if (!layout) {
                diags.Error(where + "RS 盘上尺寸越界（comp_size=" + std::to_string(p.comp_size) +
                            "），跳过该页");
                failed = true;
                continue;
            }
            if (layout->disk_size > file.size() - addr) {
                diags.Error(where + "RS 盘上范围越界（disk_size=" +
                            std::to_string(layout->disk_size) + "，可读 " +
                            std::to_string(file.size() - addr) + "），跳过该页");
                failed = true;
                continue;
            }
            payload = compression::DeinterleaveRs(file, static_cast<std::size_t>(addr),
                                     layout->blocks, compression::kRsData);
            prefixes = {kCheckBlockSize, std::size_t{0}};
        } else {
            const std::size_t take = static_cast<std::size_t>(
                std::min<std::uint64_t>(static_cast<std::uint64_t>(comp), file.size() - addr));
            if (take == 0) {
                diags.Error(where + "页载荷长度为 0（comp_size=" + std::to_string(p.comp_size) +
                            "），跳过该页");
                failed = true;
                continue;
            }
            if (take < static_cast<std::size_t>(comp)) {

                diags.Error(where + "页载荷截断（可读 " + std::to_string(take) + " / 声明 " +
                            std::to_string(comp) + "），跳过该页");
                failed = true;
                continue;
            }
            payload.assign(file.begin() + static_cast<std::ptrdiff_t>(addr),
                           file.begin() + static_cast<std::ptrdiff_t>(addr + take));
            prefixes = {std::size_t{0}};
        }

        std::vector<std::uint8_t> decoded;
        if (p.comp_size == p.uncomp_size) {

            const std::size_t got = std::min<std::size_t>(want, payload.size());
            if (got < want) {
                diags.Error(where + "未压缩页短读（读得 " + std::to_string(got) + " / 应有 " +
                            std::to_string(want) + "），跳过该页");
                failed = true;
                continue;
            }
            decoded.assign(payload.begin(), payload.begin() + static_cast<std::ptrdiff_t>(got));
            if (p.checksum != 0 && compression::PageChecksum(0, decoded) != p.checksum) {
                diags.Error(where + "未压缩页校验和不符（声明 " + std::to_string(p.checksum) +
                            "），跳过该页");
                failed = true;
                continue;
            }
        } else {
            for (const auto prefix : prefixes) {
                if (payload.size() <= prefix) continue;
                const std::size_t avail = std::min<std::size_t>(
                    static_cast<std::size_t>(comp), payload.size() - prefix);
                if (avail == 0) continue;
                const auto r = compression::DecompressAc21(
                    std::span<const std::uint8_t>(payload).subspan(prefix, avail), want);
                if (!r) continue;

                if (p.checksum != 0 &&
                    compression::PageChecksum(0, r->output) == p.checksum) {
                    decoded = r->output;
                    break;
                }
                if (p.checksum == 0) {
                    std::size_t nonzero = 0;
                    for (const auto b : r->output) if (b != 0) ++nonzero;
                    if (nonzero > r->output.size() / 8) {
                        decoded = r->output;
                        break;
                    }
                }
            }
            if (decoded.empty()) {
                diags.Error(where + "解压失败（comp=" + std::to_string(comp) +
                            " uncomp=" + std::to_string(want) + "），跳过该页");
                failed = true;
                continue;
            }
        }

        const std::size_t room = buffer.size() - static_cast<std::size_t>(p.offset);
        if (room == 0) {
            diags.Error(where + "写回偏移落在节缓冲之外（offset=" + std::to_string(p.offset) +
                        "），跳过该页");
            failed = true;
            continue;
        }
        if (decoded.size() > room) {
            diags.Error("R2007: 节 " + sec->name + " 第 " + std::to_string(p.number) + " 页产出 " +
                        std::to_string(decoded.size()) + " 字节超出节剩余容量 " +
                        std::to_string(room) + "，拒绝截断");
            failed = true;
            continue;
        }
        std::memcpy(buffer.data() + p.offset, decoded.data(), decoded.size());
        any = true;
    }

    if (failed) return std::nullopt;
    if (!any) return std::nullopt;

    Section out(sec->name, 0, static_cast<std::uint32_t>(sec->data_size > 0 ? sec->data_size : 0),
                static_cast<std::uint32_t>(buffer.size()), true);
    out.SetData(std::move(buffer));
    return out;
}

}
