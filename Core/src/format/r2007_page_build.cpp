#include "dwg/core/format/r2007_page_build.hpp"

#include <algorithm>
#include <array>
#include <cstring>

#include "dwg/core/compression/crc64_ac21.hpp"
#include "dwg/core/compression/lz77_ac21_compress.hpp"
#include "dwg/core/compression/rs_encoder_ac21.hpp"

namespace dwg::core::format::detail {
namespace {

constexpr std::uint64_t kDataDataBytes = 251;
constexpr std::uint64_t kSysDataBytes = 239;
constexpr std::uint64_t kRsN = 255;
constexpr std::uint64_t kDefaultPageCapacity = 63488;

struct StoredStream {
    std::vector<std::uint8_t> bytes;
    bool compressed = false;
};

StoredStream StoreBest(std::span<const std::uint8_t> uncomp, bool allow_compress) {
    StoredStream s;
    s.bytes.assign(uncomp.begin(), uncomp.end());
    if (!allow_compress) return s;
    auto packed = compression::CompressAc21(uncomp);
    if (packed.size() < uncomp.size()) {
        s.bytes = std::move(packed);
        s.compressed = true;
    }
    return s;
}

}

std::uint64_t Align8(std::uint64_t v) noexcept { return (v + 7ULL) & ~7ULL; }
std::uint64_t Align32(std::uint64_t v) noexcept { return (v + 31ULL) & ~31ULL; }

std::uint64_t SystemPageSize(std::uint64_t uncomp_len) noexcept {
    const std::uint64_t a8 = Align8(uncomp_len);
    const std::uint64_t need = (a8 * 2 + kSysDataBytes - 1) / kSysDataBytes * kRsN;
    return std::max<std::uint64_t>(0x400, Align32(need));
}

R2007PagePlan BuildDataPage(std::span<const std::uint8_t> uncomp, std::int64_t id,
                            std::uint64_t offset, bool rs_encoded, Rng& rng) {
    R2007PagePlan plan;
    plan.number = id;
    plan.offset = offset;
    plan.uncomp_size = uncomp.size();
    plan.checksum = compression::PageChecksum(0, uncomp);

    const StoredStream stored = StoreBest(uncomp, rs_encoded);
    plan.comp_size = stored.bytes.size();
    plan.crc = compression::MirroredCrc64(
        0, static_cast<std::uint32_t>(plan.comp_size), stored.bytes);

    if (!rs_encoded) {

        const std::uint64_t a8 = Align8(plan.comp_size);
        const std::uint64_t factor = (a8 + kDataDataBytes - 1) / kDataDataBytes;

        std::array<std::uint8_t, kDataDataBytes> scratch{};
        rng.FillRandom(std::span<std::uint8_t>(scratch));

        const std::uint64_t body_len = a8 + compression::kRsDataCheckBytes * factor;
        plan.disk.assign(static_cast<std::size_t>(Align32(body_len)), 0);
        std::memcpy(plan.disk.data(), stored.bytes.data(), stored.bytes.size());
        std::array<std::uint8_t, kDataDataBytes> block{};
        for (std::uint64_t s = 0; s < factor; ++s) {
            block.fill(0);
            const std::uint64_t st = s * kDataDataBytes;

            const std::uint64_t filled =
                std::min<std::uint64_t>(kDataDataBytes, a8 - st);
            const std::uint64_t data_take =
                std::min<std::uint64_t>(filled, plan.comp_size - st);
            std::memcpy(block.data(), stored.bytes.data() + st,
                        static_cast<std::size_t>(data_take));

            if (filled < kDataDataBytes) {

                std::memcpy(block.data() + filled, scratch.data(),
                            static_cast<std::size_t>(kDataDataBytes - filled));
            }
            std::array<std::uint8_t, kDataDataBytes + compression::kRsDataCheckBytes> cw{};
            compression::EncodeRsAc21Block(block, compression::kRsDataPrimPoly, cw);
            std::memcpy(plan.disk.data() + a8 + s * compression::kRsDataCheckBytes,
                        cw.data() + kDataDataBytes, compression::kRsDataCheckBytes);
        }

        constexpr std::uint64_t kFillPeriod = compression::CrcRandomEncoder::kPaddingSize * 4;
        for (std::uint64_t off = body_len; off < plan.disk.size(); off += kFillPeriod) {
            const std::uint64_t chunk = std::min<std::uint64_t>(kFillPeriod, plan.disk.size() - off);
            rng.FillRandom(std::span<std::uint8_t>(plan.disk).subspan(
                static_cast<std::size_t>(off), static_cast<std::size_t>(chunk)));
        }
        return plan;
    }

    const std::uint64_t a8 = Align8(plan.comp_size);
    const std::uint64_t factor = (a8 + kDataDataBytes - 1) / kDataDataBytes;
    std::vector<std::uint8_t> pre(static_cast<std::size_t>(factor * kDataDataBytes), 0);
    std::memcpy(pre.data(), stored.bytes.data(), stored.bytes.size());

    if (pre.size() > a8) {
        rng.FillRandom(std::span<std::uint8_t>(pre).subspan(static_cast<std::size_t>(a8)));
    }
    const auto rs = compression::EncodeRsAc21(pre, static_cast<int>(factor),
                                              static_cast<int>(kDataDataBytes),
                                              compression::kRsDataPrimPoly);
    plan.disk.assign(static_cast<std::size_t>(Align32(rs.size())), 0);
    std::memcpy(plan.disk.data(), rs.data(), rs.size());
    return plan;
}

R2007SystemPagePlan BuildSystemPage(std::span<const std::uint8_t> uncomp, Rng& rng) {
    R2007SystemPagePlan plan;
    plan.uncomp = uncomp.size();
    plan.crc_uncomp = compression::MirroredCrc64(
        0, static_cast<std::uint32_t>(uncomp.size()), uncomp);

    const StoredStream stored = StoreBest(uncomp, true);
    plan.comp = stored.bytes.size();
    plan.crc_comp = compression::MirroredCrc64(
        0, static_cast<std::uint32_t>(plan.comp), stored.bytes);

    plan.page_size = SystemPageSize(uncomp.size());
    const std::uint64_t a8 = Align8(plan.comp);

    const std::uint64_t blocks_in_page = plan.page_size / kRsN;
    plan.correction = static_cast<std::int64_t>(
        std::max<std::uint64_t>(2, blocks_in_page * kSysDataBytes / a8));
    const std::uint64_t pesize = a8 * static_cast<std::uint64_t>(plan.correction);
    const std::uint64_t blocks = (pesize + kSysDataBytes - 1) / kSysDataBytes;

    std::vector<std::uint8_t> pre(static_cast<std::size_t>(blocks * kSysDataBytes), 0);
    for (std::int64_t i = 0; i < plan.correction; ++i) {
        const std::size_t dst = static_cast<std::size_t>(i) * static_cast<std::size_t>(a8);
        if (dst >= pre.size()) break;
        const std::size_t take = std::min(stored.bytes.size(), pre.size() - dst);
        if (take == 0) break;
        std::memcpy(pre.data() + dst, stored.bytes.data(), take);
    }

    if (pre.size() > pesize) {
        rng.FillRandom(std::span<std::uint8_t>(pre).subspan(static_cast<std::size_t>(pesize)));
    }

    const auto rs = compression::EncodeRsAc21(pre, static_cast<int>(blocks),
                                              static_cast<int>(kSysDataBytes),
                                              compression::kRsSystemPrimPoly);
    plan.page.assign(static_cast<std::size_t>(plan.page_size), 0);
    std::memcpy(plan.page.data(), rs.data(), std::min<std::size_t>(rs.size(), plan.page.size()));
    return plan;
}

std::uint64_t DefaultPageCapacity() noexcept { return kDefaultPageCapacity; }

}
