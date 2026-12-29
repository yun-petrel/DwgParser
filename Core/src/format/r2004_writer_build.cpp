#include "dwg/core/format/r2004_writer_build.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "dwg/core/compression/crc.hpp"
#include "dwg/core/compression/r2004_checksum.hpp"
#include "dwg/core/compression/rs_decoder.hpp"
#include "dwg/core/compression/rs_encoder.hpp"
#include "dwg/core/format/container_r2004.hpp"
#include "dwg/core/format/r2004_target_header.hpp"
#include "dwg/core/format/r2004_writer.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::format {
namespace {

constexpr std::uint32_t kSystemSectionType = 0x41630E3B;
constexpr std::uint32_t kInfoSectionType = 0x4163003B;
constexpr std::uint32_t kPageType = 0x4163043B;
constexpr std::uint32_t kPageMaskSeed = 0x4164536B;
constexpr int kSystemPageHeaderSize = 20;
constexpr int kHeaderFieldSize = 108;
constexpr std::uint32_t kMaxDecompSize = 0x7400;

std::uint64_t Align32(std::uint64_t v) noexcept { return (v + 31ULL) & ~31ULL; }

void PutU32(std::uint8_t* p, std::uint32_t v) {
    p[0] = static_cast<std::uint8_t>(v & 0xFF);
    p[1] = static_cast<std::uint8_t>((v >> 8) & 0xFF);
    p[2] = static_cast<std::uint8_t>((v >> 16) & 0xFF);
    p[3] = static_cast<std::uint8_t>((v >> 24) & 0xFF);
}

void PutU64(std::uint8_t* p, std::uint64_t v) {
    PutU32(p, static_cast<std::uint32_t>(v & 0xFFFFFFFF));
    PutU32(p + 4, static_cast<std::uint32_t>(v >> 32));
}

std::uint32_t GetU32(const std::vector<std::uint8_t>& d, std::size_t off) {
    return static_cast<std::uint32_t>(d[off]) | (static_cast<std::uint32_t>(d[off + 1]) << 8) |
           (static_cast<std::uint32_t>(d[off + 2]) << 16) |
           (static_cast<std::uint32_t>(d[off + 3]) << 24);
}

void LcgXor(std::span<const std::uint8_t> in, std::uint8_t* out) {
    std::uint32_t seed = 1;
    for (std::size_t i = 0; i < in.size(); ++i) {
        seed = static_cast<std::uint32_t>(static_cast<std::uint64_t>(seed) * 0x343FD + 0x269EC3);
        out[i] = static_cast<std::uint8_t>(in[i] ^ (seed >> 16));
    }
}

void ApplyAssembleDiagnostics(R2004Writer::BuildRequest& request) {

    const char* swap = std::getenv("DWG_SWAP_SECTIONS");
    if (swap == nullptr) return;
    const std::string spec(swap);
    std::size_t pos = 0;
    while (pos <= spec.size()) {
        const std::size_t e = spec.find(';', pos);
        const std::string item = spec.substr(pos, e == std::string::npos ? std::string::npos
                                                                        : e - pos);
        pos = (e == std::string::npos) ? spec.size() + 1 : e + 1;
        if (item.empty()) continue;
        const std::size_t eq = item.find('=');
        if (eq == std::string::npos) continue;
        std::ifstream in(item.substr(eq + 1), std::ios::binary);
        if (!in) continue;
        std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)),
                                        std::istreambuf_iterator<char>());
        for (auto& s2 : request.sections) {
            if (s2.name != item.substr(0, eq)) continue;
            s2.content = bytes;
            s2.payloads.clear();
        }
    }
}

int ResolveTypeId(const std::string& name, int given) {
    if (given != 0) return given;
    struct Pair { const char* name; int id; };
    static constexpr Pair kTable[] = {
        {"AcDb:Header", 1},        {"AcDb:AuxHeader", 2},      {"AcDb:Classes", 3},
        {"AcDb:Handles", 4},       {"AcDb:Template", 5},       {"AcDb:ObjFreeSpace", 6},
        {"AcDb:AcDbObjects", 7},   {"AcDb:RevHistory", 8},     {"AcDb:SummaryInfo", 9},
        {"AcDb:Preview", 10},      {"AcDb:AppInfo", 11},       {"AcDb:FileDepList", 12},
        {"AcDb:AppInfoHistory", 12}, {"AcDb:AcDsPrototype_1b", 13}, {"AcDb:Security", 14},
        {"AcDb:VBAProject", 15},   {"AcDb:Signature", 16},
    };
    for (const auto& e : kTable) {
        if (name == e.name) return e.id;
    }
    return 0x20;
}

bool IsRawSection(const std::string& name) {
    return name == "AcDb:FileDepList" || name == "AcDb:AppInfo" ||
           name == "AcDb:Preview" || name == "AcDb:SummaryInfo";
}

std::uint32_t PageCapacity(const std::string& name, std::size_t content_size,
                           std::uint32_t inherited) {
    if (inherited != 0) {

        return std::min<std::uint32_t>(
            inherited, static_cast<std::uint32_t>(compression::kMaxReasonableSize));
    }
    if (IsRawSection(name)) {
        const std::uint64_t rounded = (static_cast<std::uint64_t>(content_size) + 127ULL) & ~127ULL;
        return static_cast<std::uint32_t>(std::max<std::uint64_t>(128ULL, rounded));
    }
    return kMaxDecompSize;
}

struct SectionPlan {
    std::string name;
    int type_id = 0;
    std::vector<std::uint8_t> content;
    bool raw = false;

    std::uint32_t capacity = kMaxDecompSize;

    std::uint32_t unknown = 1;
    std::uint32_t encrypted = 0;
    std::vector<std::vector<std::uint8_t>> payloads;
    std::uint64_t file_address = 0;
    std::uint64_t file_size = 0;
    int record_number = 0;

    bool page_less = false;
    std::uint64_t declared_size = 0;

    [[nodiscard]] int PageCount() const noexcept {

        if (!payloads.empty()) return static_cast<int>(payloads.size());
        if (page_less) return 0;
        const auto n = content.size();
        return n == 0 ? 1
                      : static_cast<int>((n + capacity - 1) / static_cast<std::size_t>(capacity));
    }
    [[nodiscard]] std::uint64_t DescriptorSize() const noexcept {
        return page_less ? declared_size : content.size();
    }
    [[nodiscard]] std::uint64_t PageFileLen(std::size_t j) const noexcept {
        return 32 + Align32(payloads[j].size());
    }
    [[nodiscard]] std::uint64_t TotalFileSize() const noexcept {
        std::uint64_t total = 0;
        for (std::size_t j = 0; j < payloads.size(); ++j) total += PageFileLen(j);
        return total;
    }
    [[nodiscard]] std::uint64_t PageDataSize(std::size_t j) const noexcept {
        return payloads[j].size();
    }
};

void PreparePages(SectionPlan& s) {
    const int pages = s.PageCount();
    if (!s.payloads.empty()) {

        if (std::getenv("DWG_DEBUG_PAGES") != nullptr) {
            std::fprintf(stderr, "[pg] %-24s PRESET pages=%d\n", s.name.c_str(), pages);
        }
        return;
    }
    s.payloads.assign(static_cast<std::size_t>(pages), {});
if (s.page_less) return;
    if (std::getenv("DWG_DEBUG_PAGES") != nullptr) {
        std::fprintf(stderr, "[pg] %-24s raw=%d cap=%u content=%zu pages=%d\n", s.name.c_str(),
                     s.raw ? 1 : 0, s.capacity, s.content.size(), pages);
    }
    for (int j = 0; j < pages; ++j) {
        const std::size_t off = static_cast<std::size_t>(j) * s.capacity;
        const std::size_t avail = off < s.content.size() ? s.content.size() - off : 0;
        const std::size_t len = std::min<std::size_t>(avail, s.capacity);
        if (s.raw) {

            std::vector<std::uint8_t> page(s.capacity, 0);
            if (len > 0) std::memcpy(page.data(), s.content.data() + off, len);
            if (std::getenv("DWG_DEBUG_PAGES") != nullptr) {
                std::fprintf(stderr, "  [prep] %-22s j=%d off=%zu len=%zu cap=%u -> %02x %02x %02x\n",
                             s.name.c_str(), j, off, len, s.capacity, page[0], page[1], page[2]);
            }
            s.payloads[static_cast<std::size_t>(j)] = std::move(page);
        } else {

            const std::size_t pad_to =
                std::min<std::size_t>(s.capacity, static_cast<std::size_t>(kMaxDecompSize));
            std::vector<std::uint8_t> slice(pad_to, 0);
            if (len > 0) std::memcpy(slice.data(), s.content.data() + off, std::min(len, pad_to));

            s.payloads[static_cast<std::size_t>(j)] = compression::CompressRs(slice);
        }
    }
}

void WriteDataPages(std::vector<std::uint8_t>& file, const SectionPlan& s) {
    std::uint64_t addr = s.file_address;
    const int pages = s.PageCount();
    for (int j = 0; j < pages; ++j) {
        const auto& payload = s.payloads[static_cast<std::size_t>(j)];
        if (std::getenv("DWG_DEBUG_PAGES") != nullptr) {
            std::fprintf(stderr, "[wr] %-24s j=%d raw=%d addr=%#llx len=%zu first=%02x %02x %02x\n",
                         s.name.c_str(), j, s.raw ? 1 : 0,
                         static_cast<unsigned long long>(addr), payload.size(),
                         payload.size() > 0 ? payload[0] : 0,
                         payload.size() > 1 ? payload[1] : 0,
                         payload.size() > 2 ? payload[2] : 0);
        }
        const auto data_len = static_cast<std::uint32_t>(payload.size());
        const auto page_file_len =
            static_cast<std::uint32_t>(32 + Align32(payload.size()));

        const auto data_crc =
            compression::ComputeR2004Checksum(0, std::span<const std::uint8_t>(payload));

        std::array<std::uint32_t, 8> h{};
        h[0] = kPageType;
        h[1] = static_cast<std::uint32_t>(s.type_id);
        h[2] = data_len;
        h[3] = page_file_len;
        h[4] = static_cast<std::uint32_t>(static_cast<std::uint64_t>(j) * s.capacity);
        h[5] = 0;
        h[7] = data_crc;

        std::array<std::uint8_t, 32> plain{};
        for (int k = 0; k < 8; ++k) PutU32(plain.data() + 4 * k, h[k]);
        h[6] = compression::ComputeR2004Checksum(data_crc, plain);

        const std::uint32_t mask = kPageMaskSeed ^ static_cast<std::uint32_t>(addr);
        std::array<std::uint8_t, 32> enc{};
        for (int k = 0; k < 8; ++k) PutU32(enc.data() + 4 * k, h[k] ^ mask);

        std::memcpy(file.data() + addr, enc.data(), 32);
        std::memcpy(file.data() + addr + 32, payload.data(), payload.size());
        addr += page_file_len;
    }
}

void WriteSystemPage(std::vector<std::uint8_t>& file, std::uint64_t addr, std::uint32_t magic,
                     std::size_t content_size, std::span<const std::uint8_t> payload) {
    std::array<std::uint8_t, 20> hdr{};
    PutU32(hdr.data(), magic);
    PutU32(hdr.data() + 4, static_cast<std::uint32_t>(content_size));
    PutU32(hdr.data() + 8, static_cast<std::uint32_t>(payload.size()));

    PutU32(hdr.data() + 12, 2);
    const auto cs1 = compression::ComputeR2004Checksum(
        0, std::span<const std::uint8_t>(hdr.data(), 20), true);
    const auto cs2 = compression::ComputeR2004Checksum(cs1, payload);
    PutU32(hdr.data() + 16, cs2);
    std::memcpy(file.data() + addr, hdr.data(), 20);
    std::memcpy(file.data() + addr + 20, payload.data(), payload.size());
}

std::vector<std::uint8_t> BuildInfoContent(const std::vector<SectionPlan>& plans) {
    const std::size_t total = plans.size() + 1;
    std::size_t pages = 0;
    for (const auto& p : plans) pages += static_cast<std::size_t>(p.PageCount());
    std::vector<std::uint8_t> buf(20 + total * 96 + pages * 16, 0);

    std::size_t q = 0;
    PutU32(buf.data() + q, static_cast<std::uint32_t>(total)); q += 4;
    PutU32(buf.data() + q, 2); q += 4;
    PutU32(buf.data() + q, kMaxDecompSize); q += 4;
    PutU32(buf.data() + q, 0); q += 4;
    PutU32(buf.data() + q, static_cast<std::uint32_t>(total)); q += 4;

    const auto write_desc = [&buf, &q](std::uint64_t size, std::uint32_t num_pages,
                                       std::uint32_t max_decomp, std::uint32_t unknown,
                                       std::uint32_t comp_type, std::uint32_t type_id,
                                       std::uint32_t encrypted, const std::string& name) {
        PutU64(buf.data() + q, size); q += 8;
        PutU32(buf.data() + q, num_pages); q += 4;
        PutU32(buf.data() + q, max_decomp); q += 4;
        PutU32(buf.data() + q, unknown); q += 4;
        PutU32(buf.data() + q, comp_type); q += 4;
        PutU32(buf.data() + q, type_id); q += 4;
        PutU32(buf.data() + q, encrypted); q += 4;
        const std::size_t name_len = std::min<std::size_t>(name.size(), 63);
        if (name_len > 0) std::memcpy(buf.data() + q, name.data(), name_len);
        q += 64;
    };
    write_desc(0, 0, kMaxDecompSize, 1, 2, 0, 0, "");

    for (const auto& p : plans) {
        const int page_count = p.PageCount();
        write_desc(p.DescriptorSize(), static_cast<std::uint32_t>(page_count), p.capacity,
                   p.unknown, p.raw ? 1U : 2U, static_cast<std::uint32_t>(p.type_id),
                   p.encrypted, p.name);
        for (int j = 0; j < page_count; ++j) {
            PutU32(buf.data() + q, static_cast<std::uint32_t>(p.record_number + j)); q += 4;
            PutU32(buf.data() + q,
                   static_cast<std::uint32_t>(p.PageDataSize(static_cast<std::size_t>(j))));
            q += 4;
            PutU64(buf.data() + q,
                   static_cast<std::uint64_t>(j) * p.capacity); q += 8;
        }
    }
    return buf;
}

std::vector<std::uint8_t> BuildPageMap(const std::vector<SectionPlan>& plans,
                                       std::uint32_t info_num, std::uint32_t info_file_size,
                                       std::uint32_t map_num, std::uint32_t map_file_size) {
    std::size_t pages = 0;
    for (const auto& p : plans) pages += static_cast<std::size_t>(p.PageCount());
    std::vector<std::uint8_t> buf((pages + 2) * 8, 0);
    std::size_t q = 0;
    for (const auto& p : plans) {
        const int page_count = p.PageCount();
        for (int j = 0; j < page_count; ++j) {
            PutU32(buf.data() + q, static_cast<std::uint32_t>(p.record_number + j)); q += 4;
            PutU32(buf.data() + q,
                   static_cast<std::uint32_t>(p.PageFileLen(static_cast<std::size_t>(j))));
            q += 4;
        }
    }
    PutU32(buf.data() + q, info_num); q += 4;
    PutU32(buf.data() + q, info_file_size); q += 4;
    PutU32(buf.data() + q, map_num); q += 4;
    PutU32(buf.data() + q, map_file_size);
    return buf;
}

void RewriteSecondHeader(std::span<const std::uint8_t> source, std::vector<std::uint8_t>& out,
                         bool normalize_r2007,
                         std::uint32_t map_num, std::uint64_t map_addr,
                         std::uint32_t map_file_size, std::uint64_t second_header_pos,
                         std::uint32_t info_num, std::uint32_t num_sections_field) {
    std::array<std::uint8_t, kHeaderFieldSize> dec{};
    LcgXor(source.subspan(0x80, kHeaderFieldSize), dec.data());

    if (normalize_r2007) {
        dec[0x08] = 0x4A;
        dec[0x09] = 0x4D;
        dec[0x0A] = 0x42;
        dec[0x0B] = 0x00;
        for (std::size_t i = 0x18; i < 0x24; ++i) dec[i] = 0;
    }

    if (std::memcmp(dec.data(), "AcFssFcA", 8) != 0) {
        std::memset(dec.data(), 0, 11);
        std::memcpy(dec.data(), "AcFssFcA", 8);
    }

    PutU32(dec.data() + 0x0C, 0);
    PutU32(dec.data() + 0x10, kHeaderFieldSize);
    PutU32(dec.data() + 0x14, 4);
    PutU32(dec.data() + 0x24, 1);
    PutU32(dec.data() + 0x28, map_num);
    PutU64(dec.data() + 0x2C, map_addr + Align32(map_file_size) - 0x100);
    PutU64(dec.data() + 0x34, second_header_pos + 20);
    PutU32(dec.data() + 0x3C, 0);
    PutU32(dec.data() + 0x40, num_sections_field);
    PutU32(dec.data() + 0x44, 0x20);
    PutU32(dec.data() + 0x48, 0x80);
    PutU32(dec.data() + 0x4C, 0x40);
    PutU32(dec.data() + 0x50, map_num);
    PutU64(dec.data() + 0x54, map_addr - 0x100);
    PutU32(dec.data() + 0x5C, info_num);
    PutU32(dec.data() + 0x60, map_num);
    PutU32(dec.data() + 0x64, 0);

    PutU32(dec.data() + 0x68, 0);
    PutU32(dec.data() + 0x68, ComputeCrc32(dec));

    LcgXor(dec, out.data() + 0x80);

    if (source.size() >= 0x100) {
        std::memcpy(out.data() + 0xEC, source.data() + 0xEC, 0x14);
    }
}

void RebuildPatchedDataPageHeader(std::vector<std::uint8_t>& out, std::size_t address) {
    const std::uint32_t mask = kPageMaskSeed ^ static_cast<std::uint32_t>(address);
    std::uint32_t h[8];
    for (int i = 0; i < 8; ++i) h[i] = GetU32(out, address + 4 * i) ^ mask;
    const std::uint32_t data_size = h[2];
    if (address + 32 + data_size > out.size()) return;
    h[7] = compression::ComputeR2004Checksum(
        0, std::span<const std::uint8_t>(out).subspan(address + 32, data_size));
    h[6] = 0;
    std::array<std::uint8_t, 32> plain{};
    for (int i = 0; i < 8; ++i) PutU32(plain.data() + 4 * i, h[i]);
    h[6] = compression::ComputeR2004Checksum(h[7], plain);
    for (int i = 0; i < 8; ++i) PutU32(out.data() + address + 4 * i, h[i] ^ mask);
}

std::optional<std::vector<std::uint8_t>> TryPatchSameLengthSections(
    std::span<const std::uint8_t> source, const ContainerR2004& parsed,
    std::span<const SectionPlan> plans) {
    constexpr std::size_t kNoLiteral = std::numeric_limits<std::size_t>::max();
    std::unordered_map<int, std::size_t> page_addresses;
    for (const auto& entry : parsed.PageMap()) page_addresses.emplace(entry.number, entry.address);

    std::vector<std::uint8_t> out(source.begin(), source.end());
    std::set<std::size_t> touched_pages;
    bool changed = false;
    for (const auto& plan : plans) {
        const auto* original = parsed.FindSection(plan.name);
        if (original == nullptr || original->Data() == plan.content) continue;
        if (original->Data().size() != plan.content.size()) return std::nullopt;
        const SectionDescriptor* descriptor = nullptr;
        for (const auto& candidate : parsed.Descriptors()) {
            if (candidate.name == plan.name) {
                descriptor = &candidate;
                break;
            }
        }
        if (descriptor == nullptr) return std::nullopt;
        changed = true;
        bool section_patched = false;

        for (const auto& page : descriptor->pages) {
            if (page.start_offset >= plan.content.size()) continue;
            const std::size_t expected = std::min<std::size_t>(
                descriptor->max_decompressed_page_size,
                plan.content.size() - page.start_offset);
            bool page_changed = false;
            for (std::size_t i = 0; i < expected; ++i) {
                if (plan.content[page.start_offset + i] !=
                    original->Data()[page.start_offset + i]) {
                    page_changed = true;
                    break;
                }
            }
            if (!page_changed) continue;
            section_patched = true;
            const auto address_it = page_addresses.find(page.number);
            if (address_it == page_addresses.end()) return std::nullopt;
            const std::size_t address = address_it->second;
            if (address + 32 + page.compressed_size > source.size()) return std::nullopt;
            const std::uint32_t mask =
                kPageMaskSeed ^ static_cast<std::uint32_t>(address);
            if ((GetU32(out, address + 8) ^ mask) != page.compressed_size)
                return std::nullopt;
            touched_pages.insert(address);
            if (descriptor->compression_flag == 1) {
                for (std::size_t i = 0; i < expected; ++i) {
                    if (plan.content[page.start_offset + i] !=
                        original->Data()[page.start_offset + i]) {
                        out[address + 32 + i] = plan.content[page.start_offset + i];
                    }
                }
                continue;
            }
            if (descriptor->compression_flag != 2) return std::nullopt;
            const auto decoded = compression::TryDecompressSectionWithLiteralMap(
                source.subspan(address + 32, page.compressed_size), expected);
            if (!decoded || !decoded->decoded.completed ||
                decoded->decoded.output.size() > expected ||
                decoded->literal_offsets.size() != decoded->decoded.output.size()) {
                return std::nullopt;
            }
            for (std::size_t i = 0; i < expected; ++i) {
                if (plan.content[page.start_offset + i] ==
                    original->Data()[page.start_offset + i]) continue;
                if (i >= decoded->literal_offsets.size() ||
                    decoded->literal_offsets[i] == kNoLiteral) {
                    return std::nullopt;
                }
                out[address + 32 + decoded->literal_offsets[i]] =
                    plan.content[page.start_offset + i];
            }
        }
        if (!section_patched) return std::nullopt;
    }
    if (!changed) return std::nullopt;
    for (const auto address : touched_pages) RebuildPatchedDataPageHeader(out, address);
    return out;
}

std::optional<std::vector<std::uint8_t>> AssemblePlans(
    std::vector<SectionPlan> plans, DwgVersion version, bool from_r2007_second,
    std::span<const std::uint8_t> plain_source, std::span<const std::uint8_t> second_source,
    Diagnostics& diags) {
    if (plans.empty()) {
        diags.Warn("R2004 真写出：源容器里没有可写的数据节");
        return std::nullopt;
    }
    for (auto& plan : plans) PreparePages(plan);

    int total_pages = 0;
    for (auto& p : plans) {
        p.record_number = total_pages + 1;
        total_pages += p.PageCount();
    }

    const auto info_num = static_cast<std::uint32_t>(total_pages + 3);
    const auto map_num = static_cast<std::uint32_t>(total_pages + 4);
    const auto num_sections_field = static_cast<std::uint32_t>(total_pages + 2);

    std::uint64_t pos = 0x100;
    for (auto& p : plans) {
        p.file_address = pos;
        p.file_size = p.TotalFileSize();
        pos += p.file_size;
    }

    const auto info_content = BuildInfoContent(plans);

    const auto info_comp = compression::CompressRs(info_content);
    const auto info_file_size = kSystemPageHeaderSize + info_comp.size();
    const auto info_addr = Align32(pos);
    pos = Align32(info_addr + info_file_size);

    const auto map_page_count = static_cast<std::uint32_t>(total_pages + 2);
    const auto map_content_size = static_cast<std::size_t>(map_page_count) * 8;

    std::vector<std::uint8_t> map_content;
    std::vector<std::uint8_t> map_comp;
    std::uint64_t map_file_size = kSystemPageHeaderSize + compression::StoredRsSize(map_content_size);
    for (int pass = 0; pass < 8; ++pass) {
        map_content = BuildPageMap(plans, info_num,
                                   static_cast<std::uint32_t>(Align32(info_file_size)), map_num,
                                   static_cast<std::uint32_t>(Align32(map_file_size)));
        map_comp = compression::CompressRs(map_content);
        const std::uint64_t next = kSystemPageHeaderSize + map_comp.size();
        if (next == map_file_size) break;
        map_file_size = next;
    }
    const auto map_header_addr = pos;
    pos = map_header_addr + Align32(map_file_size);
    const auto second_header_pos = Align32(pos);
    const auto file_size = second_header_pos + 20 + kHeaderFieldSize;

    std::vector<std::uint8_t> file(static_cast<std::size_t>(file_size), 0);
    const std::size_t plain_len = std::min<std::size_t>(0x80, plain_source.size());
    if (plain_len > 0) std::memcpy(file.data(), plain_source.data(), plain_len);

    switch (version) {
        case DwgVersion::kAc1024: file[0x0B] = 0x06; break;
        case DwgVersion::kAc1027: file[0x0B] = 0x69; break;
        case DwgVersion::kAc1032: file[0x0B] = 0x00; break;
        default: file[0x0B] = 0x68; break;
    }
    file[0x11] = 0x21;
    file[0x12] = version == DwgVersion::kAc1032 ? 0x00 : 0xFF;
    file[0x13] = 0x27;

    if (std::getenv("DWG_KEEP_SOURCE_HEADER_BYTES") != nullptr) {
        if (plain_len >= 0x14) std::memcpy(file.data() + 0x0B, plain_source.data() + 0x0B, 9);
    }

    for (const auto& p : plans) WriteDataPages(file, p);
    WriteSystemPage(file, info_addr, kInfoSectionType, info_content.size(), info_comp);
    WriteSystemPage(file, map_header_addr, kSystemSectionType, map_content.size(), map_comp);

    const auto payload_addr = [&plans](std::string_view name) -> std::uint64_t {
        for (const auto& p : plans) {
            if (p.name == name) return p.file_address + 32;
        }
        return 0;
    };
    PutU32(file.data() + 0x0D, static_cast<std::uint32_t>(payload_addr("AcDb:Preview")));
    PutU32(file.data() + 0x20, static_cast<std::uint32_t>(payload_addr("AcDb:SummaryInfo")));

    RewriteSecondHeader(second_source, file, from_r2007_second, map_num, map_header_addr,
                        static_cast<std::uint32_t>(Align32(map_file_size)), second_header_pos,
                        info_num, num_sections_field);
    const auto tail = static_cast<std::size_t>(second_header_pos) + 20;
    std::memcpy(file.data() + second_header_pos, file.data() + 0x80, kHeaderFieldSize);
    std::memmove(file.data() + tail, file.data() + second_header_pos, kHeaderFieldSize);
    std::memset(file.data() + second_header_pos, 0, 20);
    PutU32(file.data() + second_header_pos, kSystemSectionType);
    file[second_header_pos + 12] = 0x02;
    return file;
}

}

std::optional<std::vector<std::uint8_t>> R2004Writer::TryBuild(
    std::span<const std::uint8_t> source, Diagnostics& diags,
    const SectionTransform& transform) {
    if (source.size() < 0x100) return std::nullopt;

    const auto version = ParseVersionSignature(
        std::string_view(reinterpret_cast<const char*>(source.data()), 6));

    if (version == DwgVersion::kUnknown || version == DwgVersion::kAc1021 ||
        !IsR2004Plus(version)) {
        return std::nullopt;
    }

    auto parsed = ContainerR2004::TryParse(source, version, diags);
    if (!parsed) return std::nullopt;

    std::span<const std::uint8_t> handles_content;
    if (transform) {
        for (const auto& s : parsed->Sections()) {
            if (s.Name() == "AcDb:Handles") {
                handles_content = s.Data();
                break;
            }
        }
    }

    std::vector<SectionPlan> plans;
    for (const auto& sec : parsed->Sections()) {
        SectionPlan plan;
        plan.name = sec.Name();
        int given = 0;
        std::uint32_t inherited_cap = 0;
        std::uint32_t inherited_unknown = 1;
        std::uint32_t inherited_encrypted = 0;
        int inherited_ctype = 0;
        std::uint64_t inherited_size = 0;
        bool has_descriptor = false;
        for (const auto& d : parsed->Descriptors()) {
            if (d.name != plan.name) continue;
            has_descriptor = true;
            given = d.type_id;
            inherited_cap = d.max_decompressed_page_size;
            inherited_unknown = d.unknown;
            inherited_encrypted = d.encrypted;
            inherited_ctype = d.compression_flag;
            inherited_size = static_cast<std::uint64_t>(std::max<std::int64_t>(
                d.total_decompressed_size, 0));
            break;
        }
        if (sec.Data().empty()) {

            if (has_descriptor && inherited_size > 0) {
                plan.page_less = true;
                plan.declared_size = inherited_size;
            } else {
                continue;
            }
        } else {
            plan.content.assign(sec.Data().begin(), sec.Data().end());

            if (transform) {
                SectionEditInput in{plan.name, plan.content, handles_content};
                if (auto replaced = transform(in)) plan.content = std::move(*replaced);
            }
        }
        plan.type_id = ResolveTypeId(plan.name, given);

        plan.raw = has_descriptor ? (inherited_ctype == 1) : IsRawSection(plan.name);

        plan.unknown = inherited_unknown;
        plan.encrypted = inherited_encrypted;
        plan.capacity = PageCapacity(plan.name, plan.DescriptorSize(), inherited_cap);
        plans.push_back(std::move(plan));
    }
    if (plans.empty()) {
        diags.Warn("R2004 真写出：源容器里没有可写的数据节");
        return std::nullopt;
    }
    if (transform) {
        if (auto patched = TryPatchSameLengthSections(source, *parsed, plans))
            return patched;
    }
    return AssemblePlans(std::move(plans), version, false, source, source, diags);
}

std::optional<std::vector<std::uint8_t>> R2004Writer::TryBuildFromSections(
    const BuildRequest& request, Diagnostics& diags) {
    const auto version = request.version;
    if (version == DwgVersion::kUnknown || version == DwgVersion::kAc1021 ||
        !IsR2004Plus(version)) {
        diags.Warn("R2004 跨版本组装：目标档不在 R2004 家族");
        return std::nullopt;
    }
    if (request.plain_header.size() < 0x80 || request.second_header_source.size() < 0x100) {
        diags.Warn("R2004 跨版本组装：头模板不足 0x80/0x100 字节");
        return std::nullopt;
    }

    BuildRequest live = request;
    ApplyAssembleDiagnostics(live);
    const auto& sections_ref = live.sections;

    std::vector<SectionPlan> plans;
    plans.reserve(sections_ref.size());
    std::vector<std::string> order;
    std::map<std::string, SectionPlan> by_name;
    for (const auto& s : sections_ref) {
        if (s.content.empty()) continue;
        if (s.name == "AcDb:AcDsPrototype_1b" &&
            static_cast<std::uint16_t>(version) < static_cast<std::uint16_t>(DwgVersion::kAc1027)) {
            continue;
        }
        if (by_name.find(s.name) == by_name.end()) order.push_back(s.name);
        SectionPlan plan;
        plan.name = s.name;
        plan.content = s.content;
        plan.payloads = s.payloads;
        plan.type_id = ResolveTypeId(s.name, s.type_id);
        plan.raw = IsRawSection(s.name);

        if (std::getenv("DWG_FORCE_RAW_PAGES") != nullptr) plan.raw = true;

        plan.capacity = PageCapacity(s.name, s.content.size(), s.capacity);
        plan.unknown = s.unknown;
        plan.record_number = s.record_number;

        plan.encrypted = s.encrypted;
        by_name[s.name] = std::move(plan);
    }
    for (const auto& name : order) plans.push_back(std::move(by_name[name]));

    const bool has_source_order =
        std::all_of(plans.begin(), plans.end(),
                    [](const SectionPlan& p) { return p.record_number > 0; });
    if (std::getenv("DWG_NO_SECTION_SORT") == nullptr) {
        if (has_source_order) {
            std::stable_sort(plans.begin(), plans.end(),
                             [](const SectionPlan& a, const SectionPlan& b) {
                                 return a.record_number < b.record_number;
                             });
        } else {
            std::stable_sort(plans.begin(), plans.end(),
                             [](const SectionPlan& a, const SectionPlan& b) {
                                 if (a.type_id != b.type_id) return a.type_id > b.type_id;
                                 return a.name < b.name;
                             });
        }
    }
    return AssemblePlans(std::move(plans), version, live.second_header_from_r2007,
                         live.plain_header, live.second_header_source, diags);
}

}
