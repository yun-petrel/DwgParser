#include <algorithm>
#include <array>
#include <cstring>
#include <string>
#include <vector>

#include "dwg/core/compression/crc64_ac21.hpp"
#include "dwg/core/compression/crc_random_encoder.hpp"
#include "dwg/core/compression/lz77_ac21_compress.hpp"
#include "dwg/core/compression/rs_encoder_ac21.hpp"
#include "dwg/core/format/container_r2007.hpp"
#include "dwg/core/format/r2007_template.hpp"
#include "dwg/core/format/r2007_page_build.hpp"
#include "dwg/core/format/r2007_writer.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::format {
namespace {

constexpr std::size_t kHeaderPageSize = 0x400;
constexpr std::size_t kHeaderRsFactor = 3;
constexpr std::size_t kHeaderRsData = 717;
constexpr std::size_t kHeaderRsBytes = 765;
constexpr std::size_t kCheckDataSize = 0x28;
constexpr std::size_t kMetadataSize = 0x110;
constexpr std::size_t kSectionRecordSize = 64;
constexpr std::size_t kSectionPageRecordSize = 56;
constexpr std::size_t kTerminatorSize = 64;
constexpr std::size_t kPlainHeaderSize = 0x80;

using detail::Align8;
using detail::Align32;
using detail::R2007PagePlan;
using detail::R2007SectionPlan;
using detail::R2007SystemPagePlan;
using detail::Rng;

void PutU64(std::uint8_t* p, std::uint64_t v) {
    for (int i = 0; i < 8; ++i) p[i] = static_cast<std::uint8_t>(v >> (8 * i));
}

void PutU32(std::uint8_t* p, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) p[i] = static_cast<std::uint8_t>(v >> (8 * i));
}

std::uint64_t RotateEncode(std::uint64_t value, std::uint64_t control) noexcept {
    const unsigned shift = static_cast<unsigned>(control & 0x1F);
    if (shift == 0) return value;
    return (value << shift) | (value >> (64 - shift));
}

std::vector<std::uint8_t> Utf16LeWithNul(const std::string& ascii_name) {
    std::vector<std::uint8_t> out;
    out.reserve((ascii_name.size() + 1) * 2);
    for (const char ch : ascii_name) {
        out.push_back(static_cast<std::uint8_t>(ch));
        out.push_back(0);
    }
    out.push_back(0);
    out.push_back(0);
    return out;
}

bool NameEqualsIgnoreCase(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        char x = a[i];
        char y = b[i];
        if (x >= 'A' && x <= 'Z') x = static_cast<char>(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = static_cast<char>(y - 'A' + 'a');
        if (x != y) return false;
    }
    return true;
}

std::vector<std::size_t> PageAllocationOrder(const std::vector<R2007SectionPlan>& plans) {
    static constexpr std::string_view kCanonicalFirst[] = {
        "AcDb:SummaryInfo", "AcDb:Preview", "AcDb:AppInfo", "AcDb:FileDepList"};
    std::vector<std::size_t> order;
    order.reserve(plans.size());
    for (const std::string_view name : kCanonicalFirst) {
        for (std::size_t i = 0; i < plans.size(); ++i) {
            if (NameEqualsIgnoreCase(plans[i].input.name, name)) {
                order.push_back(i);
                break;
            }
        }
    }
    for (std::size_t i = 0; i < plans.size(); ++i) {
        if (std::find(order.begin(), order.end(), i) == order.end()) order.push_back(i);
    }
    return order;
}

std::size_t SectionsMapSize(const std::vector<R2007SectionPlan>& plans) {
    std::size_t size = kTerminatorSize;
    for (const auto& p : plans) {
        size += kSectionRecordSize + (p.input.name.size() + 1) * 2 +
                p.pages.size() * kSectionPageRecordSize;
    }
    return size;
}

std::vector<std::uint8_t> BuildSectionsMap(const std::vector<R2007SectionPlan>& plans) {
    std::vector<std::uint8_t> buf(SectionsMapSize(plans), 0);
    std::size_t q = 0;
    for (const auto& plan : plans) {
        const auto name = Utf16LeWithNul(plan.input.name);
        const auto& in = plan.input;
        PutU64(buf.data() + q, static_cast<std::uint64_t>(in.content.size()));
        PutU64(buf.data() + q + 8, static_cast<std::uint64_t>(in.max_size));
        PutU64(buf.data() + q + 16, static_cast<std::uint64_t>(in.encrypted));
        PutU64(buf.data() + q + 24, static_cast<std::uint64_t>(in.hashcode));
        PutU64(buf.data() + q + 32, name.size());
        PutU64(buf.data() + q + 40, static_cast<std::uint64_t>(in.unknown));
        PutU64(buf.data() + q + 48, static_cast<std::uint64_t>(in.encoded));
        PutU64(buf.data() + q + 56, plan.pages.size());
        q += kSectionRecordSize;
        std::memcpy(buf.data() + q, name.data(), name.size());
        q += name.size();
        for (const auto& pg : plan.pages) {
            PutU64(buf.data() + q, pg.offset);
            PutU64(buf.data() + q + 8, static_cast<std::uint64_t>(in.max_size));
            PutU64(buf.data() + q + 16, static_cast<std::uint64_t>(pg.number));
            PutU64(buf.data() + q + 24, pg.uncomp_size);
            PutU64(buf.data() + q + 32, pg.comp_size);
            PutU64(buf.data() + q + 40, pg.checksum);
            PutU64(buf.data() + q + 48, pg.crc);
            q += kSectionPageRecordSize;
        }
    }

    PutU64(buf.data() + q + 8, 0xF800);
    PutU64(buf.data() + q + 48, 4);
    return buf;
}

std::vector<std::uint8_t> BuildPagesMap(const std::vector<R2007SectionPlan>& plans,
                                        const std::vector<std::size_t>& order,
                                        std::uint64_t sm_page_size, std::int64_t pm1_id,
                                        std::int64_t pm2_id, std::int64_t sm1_id,
                                        std::int64_t sm2_id, std::uint64_t pm_page_size) {
    std::size_t data_pages = 0;
    for (const auto& p : plans) data_pages += p.pages.size();
    std::vector<std::uint8_t> buf((data_pages + 4) * 16, 0);
    std::size_t q = 0;
    const auto entry = [&](std::uint64_t sz, std::int64_t id) {
        PutU64(buf.data() + q, sz);
        PutU64(buf.data() + q + 8, static_cast<std::uint64_t>(id));
        q += 16;
    };
    entry(pm_page_size, pm1_id);
    entry(pm_page_size, pm2_id);
    for (const std::size_t idx : order) {
        for (const auto& pg : plans[idx].pages) entry(pg.disk.size(), pg.number);
    }
    entry(sm_page_size, sm1_id);
    entry(sm_page_size, sm2_id);
    return buf;
}

std::array<std::uint8_t, kCheckDataSize> BuildCheckData(std::uint64_t r1, std::uint64_t r2,
                                                        std::uint64_t seed_enc) {
    std::array<std::uint8_t, kCheckDataSize> out{};
    std::array<std::uint64_t, 8> nb{};
    nb[0] = RotateEncode(r1, r2);
    nb[1] = RotateEncode(nb[0], nb[0]);
    nb[2] = RotateEncode(r2, nb[1]);
    nb[3] = RotateEncode(nb[2], nb[2]);
    nb[4] = RotateEncode(r1, nb[3]);
    nb[5] = RotateEncode(nb[4], nb[4]);
    nb[6] = RotateEncode(nb[5], nb[5]);
    nb[7] = RotateEncode(nb[6], nb[6]);
    std::array<std::uint8_t, 64> nbytes{};
    for (std::size_t i = 0; i < nb.size(); ++i) PutU64(nbytes.data() + i * 8, nb[i]);
    const auto normal_crc = compression::CheckDataNormalCrc64(r2, nbytes);

    std::array<std::uint64_t, 8> mb{};
    mb[0] = RotateEncode(r1, r2);
    mb[1] = RotateEncode(normal_crc, nb[0]);
    mb[2] = RotateEncode(r2, mb[1]);
    mb[3] = RotateEncode(normal_crc, mb[2]);
    mb[4] = RotateEncode(r1, mb[3]);
    mb[5] = RotateEncode(normal_crc, mb[4]);
    mb[6] = RotateEncode(r2, mb[5]);
    mb[7] = RotateEncode(mb[6], mb[6]);
    std::array<std::uint8_t, 64> mbytes{};
    for (std::size_t i = 0; i < mb.size(); ++i) PutU64(mbytes.data() + i * 8, mb[i]);
    const auto mirrored_crc = compression::CheckDataMirroredCrc64(r1, mbytes);

    PutU64(out.data(), normal_crc);
    PutU64(out.data() + 8, mirrored_crc);
    PutU64(out.data() + 16, r1);
    PutU64(out.data() + 24, r2);
    PutU64(out.data() + 32, seed_enc);
    return out;
}

std::array<std::uint8_t, kHeaderPageSize> BuildHeaderPage(
    std::span<const std::uint8_t> meta, Rng& rng,
    std::span<const std::uint8_t, kCheckDataSize> check_data) {
    std::array<std::uint8_t, kHeaderPageSize> page{};

    auto packed = compression::CompressAc21(meta);
    const bool use_comp = packed.size() < meta.size();
    const std::vector<std::uint8_t> stream =
        use_comp ? std::move(packed) : std::vector<std::uint8_t>(meta.begin(), meta.end());
    const auto compr_len = use_comp ? static_cast<std::int32_t>(stream.size())
                                    : -static_cast<std::int32_t>(meta.size());
    const auto compr_crc = compression::NormalCrc64(
        0, static_cast<std::uint32_t>(stream.size()), stream);

    const std::uint64_t v1 = rng.NextU64();
    std::array<std::uint8_t, 16> seq_bytes{};
    PutU64(seq_bytes.data(), v1);
    PutU64(seq_bytes.data() + 8, RotateEncode(v1, v1));
    const auto seq_crc = compression::NormalCrc64Seed1(0, 16, seq_bytes);

    std::vector<std::uint8_t> block(32 + stream.size(), 0);
    PutU64(block.data(), seq_crc);
    PutU64(block.data() + 8, v1);
    PutU64(block.data() + 16, compr_crc);
    const auto clen = static_cast<std::uint32_t>(compr_len);
    PutU32(block.data() + 0x18, clen);
    PutU32(block.data() + 0x1C, 0);
    std::memcpy(block.data() + 32, stream.data(), stream.size());
    const auto padded = static_cast<std::size_t>(Align8(block.size()));
    if (block.size() < padded) {
        const std::size_t extra = padded - block.size();
        block.resize(padded, 0);
        rng.FillRandom(std::span<std::uint8_t>(block).subspan(padded - extra));
    }

    std::vector<std::uint8_t> pre_rs(kHeaderRsData, 0);
    const std::size_t copies = kHeaderRsData / block.size();
    std::size_t off = 0;
    for (std::size_t i = 0; i < copies; ++i) {
        std::memcpy(pre_rs.data() + off, block.data(), block.size());
        off += block.size();
    }
    if (off < kHeaderRsData) {
        rng.FillRandom(std::span<std::uint8_t>(pre_rs).subspan(off));
    }

    const auto rs = compression::EncodeRsAc21(pre_rs, static_cast<int>(kHeaderRsFactor),
                                              compression::kRsSystemBlockSize,
                                              compression::kRsSystemPrimPoly);
    std::memcpy(page.data(), rs.data(), std::min<std::size_t>(rs.size(), kHeaderRsBytes));

    rng.FillRandom(std::span<std::uint8_t>(page).subspan(kHeaderRsBytes,
                                                        kHeaderPageSize - kCheckDataSize -
                                                            kHeaderRsBytes));
    std::memcpy(page.data() + (kHeaderPageSize - kCheckDataSize), check_data.data(),
                kCheckDataSize);
    return page;
}

}

void PatchPreviewDescriptors(std::vector<std::uint8_t>& content, std::uint64_t old_addr,
                             std::uint64_t new_addr);
std::uint64_t FirstPageAddressOf(const std::vector<R2007SectionPlan>& plans,
                                 const std::vector<std::size_t>& order,
                                 std::string_view name, std::uint64_t pm_page_size);

namespace {

void PlanSectionPages(R2007SectionPlan& plan, Rng& rng, std::int64_t first_id) {
    plan.pages.clear();
    const std::uint64_t capacity =
        plan.input.max_size > 0 ? static_cast<std::uint64_t>(plan.input.max_size)
                                : detail::DefaultPageCapacity();
    std::int64_t id = first_id;
    for (std::uint64_t off = 0; off < plan.input.content.size(); off += capacity) {
        const std::size_t len = static_cast<std::size_t>(
            std::min<std::uint64_t>(capacity, plan.input.content.size() - off));
        const auto slice = std::span<const std::uint8_t>(plan.input.content)
                               .subspan(static_cast<std::size_t>(off), len);
        plan.pages.push_back(
            detail::BuildDataPage(slice, id++, off, plan.input.encoded == 4, rng));
    }
}

std::int64_t TemplateFallbackMaxSize(std::size_t len) {
    const auto aligned = (static_cast<std::int64_t>(len) + 63) & ~std::int64_t{63};
    return std::max<std::int64_t>(128, aligned);
}

void RepatchPreviewPages(std::vector<R2007SectionPlan>& plans,
                         const std::vector<std::size_t>& page_order,
                         std::uint64_t source_preview_address, Rng& rng) {
    if (source_preview_address == 0) return;
    std::size_t data_pages = 0;
    for (const auto& p : plans) data_pages += p.pages.size();
    const std::uint64_t pm_size = detail::SystemPageSize((data_pages + 4) * 16);
    const std::uint64_t planned =
        FirstPageAddressOf(plans, page_order, "AcDb:Preview", pm_size);
    if (planned == 0 || planned == source_preview_address) return;
    std::int64_t first_id = 3;
    for (const std::size_t idx : page_order) {
        auto& plan = plans[idx];
        if (!NameEqualsIgnoreCase(plan.input.name, "AcDb:Preview")) {
            first_id += static_cast<std::int64_t>(plan.pages.size());
            continue;
        }
        PatchPreviewDescriptors(plan.input.content, source_preview_address, planned);
        PlanSectionPages(plan, rng, first_id);
        return;
    }
}

}

std::optional<std::vector<std::uint8_t>> AssemblePlans(
    std::vector<R2007SectionPlan>& plans, const std::vector<std::size_t>& page_order,
    std::span<const std::uint8_t> plain_header, std::uint64_t random_seed,
    std::uint64_t crc_seed) {
    Rng rng(random_seed);

    std::int64_t planned_id = 3;
    for (const std::size_t idx : page_order) {
        auto& plan = plans[idx];
        if (!plan.pages.empty()) {
            planned_id += static_cast<std::int64_t>(plan.pages.size());
            continue;
        }
        if (plan.input.content.empty()) continue;
        PlanSectionPages(plan, rng, planned_id);
        planned_id += static_cast<std::int64_t>(plan.pages.size());
    }

    std::size_t data_pages = 0;
    for (const auto& p : plans) data_pages += p.pages.size();
    const std::int64_t sm1_id = 3 + static_cast<std::int64_t>(data_pages);
    const std::int64_t sm2_id = sm1_id + 1;
    const std::int64_t pm1_id = sm1_id + 4;
    const std::int64_t pm2_id = pm1_id + 1;

    const auto sm_uncomp = BuildSectionsMap(plans);
    auto sm_page = detail::BuildSystemPage(sm_uncomp, rng);
    const std::uint64_t pm_page_size = detail::SystemPageSize((data_pages + 4) * 16);
    const auto pm_uncomp = BuildPagesMap(plans, page_order, sm_page.page_size, pm1_id, pm2_id,
                                         sm1_id, sm2_id, pm_page_size);
    auto pm_page = detail::BuildSystemPage(pm_uncomp, rng);

    std::uint64_t addr = kR2007DataAreaStart;
    pm_page.address1 = addr;
    addr += pm_page.page_size;
    pm_page.address2 = addr;
    addr += pm_page.page_size;
    for (const std::size_t idx : page_order) {
        for (auto& pg : plans[idx].pages) {
            pg.address = addr;
            addr += pg.disk.size();
        }
    }
    sm_page.address1 = addr;
    addr += sm_page.page_size;
    sm_page.address2 = addr;
    addr += sm_page.page_size;
    const std::uint64_t header_copy_addr = addr;
    const std::uint64_t file_size = addr + kHeaderPageSize;

    const auto first_page_addr = [&plans](std::string_view name) -> std::uint64_t {
        for (const auto& plan : plans) {
            if (NameEqualsIgnoreCase(plan.input.name, name) && !plan.pages.empty()) {
                return plan.pages.front().address;
            }
        }
        return 0;
    };
    const std::uint64_t preview_addr = first_page_addr("AcDb:Preview");
    const std::uint64_t summary_addr = first_page_addr("AcDb:SummaryInfo");
    const std::uint64_t app_info_addr = first_page_addr("AcDb:AppInfo");

    const std::uint64_t sm_seed = rng.EncodeCrcSeed(crc_seed);
    const std::uint64_t pm_seed = rng.EncodeCrcSeed(crc_seed);
    const std::uint64_t r1 = rng.NextU64();
    const std::uint64_t r2 = rng.NextU64();
    const std::uint64_t check_seed_enc = rng.EncodeCrcSeed(crc_seed);
    const std::uint64_t crc_seed_enc = rng.EncodeCrcSeed(crc_seed);
    const auto check_data = BuildCheckData(r1, r2, check_seed_enc);

    std::array<std::uint8_t, kMetadataSize> meta{};
    PutU64(meta.data() + 0x00, 0x70);
    PutU64(meta.data() + 0x08, file_size);
    PutU64(meta.data() + 0x10, pm_page.crc_comp);
    PutU64(meta.data() + 0x18, static_cast<std::uint64_t>(pm_page.correction));
    PutU64(meta.data() + 0x20, pm_seed);
    PutU64(meta.data() + 0x28, pm_page.address2 - kR2007DataAreaStart);
    PutU64(meta.data() + 0x30, static_cast<std::uint64_t>(pm2_id));
    PutU64(meta.data() + 0x38, 0);
    PutU64(meta.data() + 0x40, static_cast<std::uint64_t>(pm1_id));
    PutU64(meta.data() + 0x48, header_copy_addr - kR2007DataAreaStart);
    PutU64(meta.data() + 0x50, pm_page.comp);
    PutU64(meta.data() + 0x58, pm_page.uncomp);
    PutU64(meta.data() + 0x60, static_cast<std::uint64_t>(data_pages + 4));
    PutU64(meta.data() + 0x68, static_cast<std::uint64_t>(pm2_id));
    PutU64(meta.data() + 0x70, 0x20);
    PutU64(meta.data() + 0x78, 0x40);
    PutU64(meta.data() + 0x80, pm_page.crc_uncomp);
    PutU64(meta.data() + 0x88, 0xF800);
    PutU64(meta.data() + 0x90, 4);
    PutU64(meta.data() + 0x98, 1);
    PutU64(meta.data() + 0xA0, static_cast<std::uint64_t>(plans.size() + 1));
    PutU64(meta.data() + 0xA8, sm_page.crc_uncomp);
    PutU64(meta.data() + 0xB0, sm_page.comp);
    PutU64(meta.data() + 0xB8, static_cast<std::uint64_t>(sm2_id));
    PutU64(meta.data() + 0xC0, static_cast<std::uint64_t>(sm1_id));
    PutU64(meta.data() + 0xC8, sm_page.uncomp);
    PutU64(meta.data() + 0xD0, sm_page.crc_comp);
    PutU64(meta.data() + 0xD8, static_cast<std::uint64_t>(sm_page.correction));
    PutU64(meta.data() + 0xE0, sm_seed);
    PutU64(meta.data() + 0xE8, 0x60100);
    PutU64(meta.data() + 0xF0, crc_seed);
    PutU64(meta.data() + 0xF8, crc_seed_enc);
    PutU64(meta.data() + 0x100, random_seed);
    PutU64(meta.data() + 0x108, compression::HeaderCrc64(meta));

    const auto header_page = BuildHeaderPage(meta, rng, check_data);

    std::vector<std::uint8_t> file(static_cast<std::size_t>(file_size), 0);
    const std::size_t plain_len = std::min<std::size_t>(kPlainHeaderSize, plain_header.size());
    if (plain_len > 0) std::memcpy(file.data(), plain_header.data(), plain_len);
    file[0x0B] = 0x32;
    file[0x11] = 0x21;
    file[0x12] = 0xFF;
    PutU32(file.data() + 0x0D, static_cast<std::uint32_t>(preview_addr));
    PutU32(file.data() + 0x20, static_cast<std::uint32_t>(summary_addr));
    PutU32(file.data() + 0x24, 0);
    PutU32(file.data() + 0x2C, static_cast<std::uint32_t>(app_info_addr));

    std::memcpy(file.data() + 0x80, header_page.data(), kHeaderPageSize);
    std::memcpy(file.data() + pm_page.address1, pm_page.page.data(), pm_page.page.size());
    std::memcpy(file.data() + pm_page.address2, pm_page.page.data(), pm_page.page.size());
    for (const auto& plan : plans) {
        for (const auto& pg : plan.pages) {
            std::memcpy(file.data() + pg.address, pg.disk.data(), pg.disk.size());
        }
    }
    std::memcpy(file.data() + sm_page.address1, sm_page.page.data(), sm_page.page.size());
    std::memcpy(file.data() + sm_page.address2, sm_page.page.data(), sm_page.page.size());
    std::memcpy(file.data() + header_copy_addr, header_page.data(), kHeaderPageSize);
    return file;
}

std::optional<std::vector<std::uint8_t>> R2007Writer::TryBuild(
    std::span<const std::uint8_t> source, Diagnostics& diags,
    const SectionTransform& transform) {
    const auto version = ParseVersionSignature(
        std::string_view(reinterpret_cast<const char*>(source.data()), 6));
    if (version != DwgVersion::kAc1021) return std::nullopt;

    auto parsed = ContainerR2007::TryParse(source, diags);
    if (!parsed) return std::nullopt;

    std::span<const std::uint8_t> handles_content;
    std::optional<Section> handles_sec;
    if (transform) {
        handles_sec = parsed->ReadSection(source, "AcDb:Handles", diags);
        if (handles_sec) handles_content = handles_sec->Data();
    }

    std::vector<R2007SectionPlan> plans;
    plans.reserve(parsed->Sections().size());
    for (const auto& sec : parsed->Sections()) {
        auto content = parsed->ReadSection(source, sec.name, diags);
        if (!content) {
            diags.Warn("R2007 真写出：节 " + sec.name + " 解压失败");
            return std::nullopt;
        }
        R2007SectionPlan plan;
        plan.input.name = sec.name;
        plan.input.content = std::move(content->MutableData());
        plan.input.data_size = sec.data_size;
        plan.input.max_size = sec.max_size;
        plan.input.encrypted = sec.encrypted;
        plan.input.encoded = sec.encoded;

        if (plan.input.encoded != 4 && plan.input.encoded != 1) plan.input.encoded = 4;

        plan.input.hashcode = sec.hashcode;
        plan.input.unknown = sec.unknown;

        if (transform) {
            SectionEditInput in{plan.input.name, plan.input.content, handles_content};
            if (auto replaced = transform(in)) plan.input.content = std::move(*replaced);
        }
        plans.push_back(std::move(plan));
    }

    const std::vector<std::size_t> page_order = PageAllocationOrder(plans);
    Rng rng(parsed->Header().random_seed);
    const std::uint64_t crc_seed = parsed->Header().crc_seed;
    std::int64_t next_id = 3;
    for (const std::size_t idx : page_order) {
        auto& plan = plans[idx];
        const std::uint64_t capacity =
            plan.input.max_size > 0 ? static_cast<std::uint64_t>(plan.input.max_size)
                                    : detail::DefaultPageCapacity();
        for (std::uint64_t off = 0; off < plan.input.content.size(); off += capacity) {
            const std::size_t len = static_cast<std::size_t>(
                std::min<std::uint64_t>(capacity, plan.input.content.size() - off));
            const auto slice = std::span<const std::uint8_t>(plan.input.content).subspan(
                static_cast<std::size_t>(off), len);
            plan.pages.push_back(detail::BuildDataPage(slice, next_id++, off,
                                                      plan.input.encoded == 4, rng));
        }
    }

    {

        bool preview_addr_unresolved = false;
        std::size_t data_pages_now = 0;
        for (const auto& p : plans) data_pages_now += p.pages.size();
        const std::uint64_t pm_size_now =
            detail::SystemPageSize((data_pages_now + 4) * 16);

        std::uint64_t source_preview_addr = 0;
        for (const auto& sec : parsed->Sections()) {
            if (sec.name != "AcDb:Preview" || sec.pages.empty()) continue;

            if (!parsed->TryGetPageAddress(sec.pages.front().number, source_preview_addr)) {
                source_preview_addr = 0;
                preview_addr_unresolved = true;
            }
            break;
        }
        const std::uint64_t planned_preview_addr =
            FirstPageAddressOf(plans, page_order, "AcDb:Preview", pm_size_now);

        if (!preview_addr_unresolved && source_preview_addr != 0 && planned_preview_addr != 0 &&
            planned_preview_addr != source_preview_addr) {
            for (std::size_t pi = 0; pi < page_order.size(); ++pi) {
                auto& plan = plans[page_order[pi]];
                if (plan.input.name != "AcDb:Preview") continue;
                PatchPreviewDescriptors(plan.input.content, source_preview_addr,
                                        planned_preview_addr);

                std::int64_t rebuild_id = 3;
                for (std::size_t k = 0; k < pi; ++k) {
                    rebuild_id += static_cast<std::int64_t>(plans[page_order[k]].pages.size());
                }
                const std::uint64_t capacity =
                    plan.input.max_size > 0 ? static_cast<std::uint64_t>(plan.input.max_size)
                                            : detail::DefaultPageCapacity();
                plan.pages.clear();
                for (std::uint64_t off = 0; off < plan.input.content.size(); off += capacity) {
                    const std::size_t len = static_cast<std::size_t>(
                        std::min<std::uint64_t>(capacity, plan.input.content.size() - off));
                    const auto slice =
                        std::span<const std::uint8_t>(plan.input.content).subspan(
                            static_cast<std::size_t>(off), len);
                    plan.pages.push_back(detail::BuildDataPage(
                        slice, rebuild_id++, off, plan.input.encoded == 4, rng));
                }
                break;
            }
        }
    }

    return AssemblePlans(plans, page_order, source, parsed->Header().random_seed, crc_seed);
}

std::optional<std::vector<std::uint8_t>> R2007Writer::TryBuildFromSections(
    const BuildRequest& request, Diagnostics& diags) {
    if (request.plain_header.size() < kPlainHeaderSize) {
        diags.Warn("R2007 跨版本组装：明文头不足 0x80 字节");
        return std::nullopt;
    }
    std::vector<R2007SectionPlan> plans;
    plans.reserve(request.sections.size());
    for (const auto& s : request.sections) {
        if (s.content.empty()) continue;
        R2007SectionPlan plan;
        plan.input.name = s.name;
        plan.input.content = s.content;
        plan.input.data_size = static_cast<std::int64_t>(s.content.size());

        if (const auto attrs = LookupR2007SectionAttrs(s.name); attrs) {
            plan.input.max_size = attrs->max_size > 0
                                      ? attrs->max_size
                                      : TemplateFallbackMaxSize(s.content.size());
            plan.input.encrypted = attrs->encrypted;
            plan.input.hashcode = attrs->hashcode;
            plan.input.unknown = attrs->unknown;
            plan.input.encoded = attrs->encoded;
        } else {
            plan.input.max_size = TemplateFallbackMaxSize(s.content.size());
            plan.input.encrypted = s.encrypted;
            plan.input.hashcode = s.hashcode;
            plan.input.unknown = s.unknown64;
            plan.input.encoded = s.encoded != 0 ? s.encoded : 4;
        }
        plans.push_back(std::move(plan));
    }
    if (plans.empty()) {
        diags.Warn("R2007 跨版本组装：没有可写的数据节");
        return std::nullopt;
    }

    const std::vector<std::size_t> page_order = PageAllocationOrder(plans);
    Rng rng(request.random_seed);
    std::int64_t next_id = 3;
    for (const std::size_t idx : page_order) {
        PlanSectionPages(plans[idx], rng, next_id);
        next_id += static_cast<std::int64_t>(plans[idx].pages.size());
    }

    RepatchPreviewPages(plans, page_order, request.preview_source_address, rng);
    return AssemblePlans(plans, page_order, request.plain_header, request.random_seed,
                         request.crc_seed);
}

void PatchPreviewDescriptors(std::vector<std::uint8_t>& content, std::uint64_t old_addr,
                             std::uint64_t new_addr) {
    if (content.size() < 26) return;
    const auto delta = static_cast<std::int64_t>(new_addr) - static_cast<std::int64_t>(old_addr);
    if (delta == 0) return;
    const int count = content[20];
    for (int i = 0; i < count; ++i) {
        const std::size_t o = 21 + static_cast<std::size_t>(i) * 9;
        if (o + 9 > content.size()) break;
        const auto start = static_cast<std::int64_t>(static_cast<std::uint32_t>(content[o + 1]) |
                                                     (static_cast<std::uint32_t>(content[o + 2]) << 8) |
                                                     (static_cast<std::uint32_t>(content[o + 3]) << 16) |
                                                     (static_cast<std::uint32_t>(content[o + 4]) << 24));
        const auto shifted = static_cast<std::uint32_t>(start + delta);
        PutU32(content.data() + o + 1, shifted);
    }
}

std::uint64_t FirstPageAddressOf(const std::vector<R2007SectionPlan>& plans,
                                 const std::vector<std::size_t>& order,
                                 std::string_view name, std::uint64_t pm_page_size) {
    std::uint64_t addr = kR2007DataAreaStart + pm_page_size * 2;
    for (const std::size_t idx : order) {
        const auto& plan = plans[idx];
        if (NameEqualsIgnoreCase(plan.input.name, name) && !plan.pages.empty()) return addr;
        for (const auto& pg : plan.pages) addr += pg.disk.size();
    }
    return 0;
}

}
