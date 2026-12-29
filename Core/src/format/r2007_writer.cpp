#include "dwg/core/format/r2007_writer.hpp"

#include <cstring>
#include <vector>

#include "dwg/core/compression/crc64_ac21.hpp"
#include "dwg/core/compression/crc_random_encoder.hpp"
#include "dwg/core/compression/lz77_ac21.hpp"
#include "dwg/core/compression/lz77_ac21_compress.hpp"
#include "dwg/core/compression/rs_encoder_ac21.hpp"
#include "dwg/core/compression/rs_interleave.hpp"
#include "dwg/core/format/container_r2007.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::format {
namespace {

constexpr std::size_t kCheckBlockSize = 32;
constexpr int kHeaderRsFactor = 3;
constexpr std::size_t kMetadataSize = 0x110;

void PutU64Le(std::uint8_t* p, std::uint64_t v) {
    for (int i = 0; i < 8; ++i) p[i] = static_cast<std::uint8_t>(v >> (8 * i));
}

void PutI32Le(std::uint8_t* p, std::int32_t v) {
    const auto u = static_cast<std::uint32_t>(v);
    p[0] = static_cast<std::uint8_t>(u);
    p[1] = static_cast<std::uint8_t>(u >> 8);
    p[2] = static_cast<std::uint8_t>(u >> 16);
    p[3] = static_cast<std::uint8_t>(u >> 24);
}

struct HeaderCheckBlock {
    std::uint64_t seq_crc = 0;
    std::uint64_t seq_key = 0;
    std::uint64_t compr_crc = 0;
    std::int32_t compr_len = 0;
    std::int32_t len2 = 0;
};

HeaderCheckBlock ParseCheckBlock(std::span<const std::uint8_t> pedata) {
    HeaderCheckBlock b;
    for (int i = 0; i < 8; ++i) {
        b.seq_crc |= static_cast<std::uint64_t>(pedata[i]) << (8 * i);
        b.seq_key |= static_cast<std::uint64_t>(pedata[8 + i]) << (8 * i);
        b.compr_crc |= static_cast<std::uint64_t>(pedata[16 + i]) << (8 * i);
    }
    b.compr_len = static_cast<std::int32_t>(static_cast<std::uint32_t>(pedata[0x18]) |
                                            (static_cast<std::uint32_t>(pedata[0x19]) << 8) |
                                            (static_cast<std::uint32_t>(pedata[0x1A]) << 16) |
                                            (static_cast<std::uint32_t>(pedata[0x1B]) << 24));
    b.len2 = static_cast<std::int32_t>(static_cast<std::uint32_t>(pedata[0x1C]) |
                                       (static_cast<std::uint32_t>(pedata[0x1D]) << 8) |
                                       (static_cast<std::uint32_t>(pedata[0x1E]) << 16) |
                                       (static_cast<std::uint32_t>(pedata[0x1F]) << 24));
    return b;
}

}

std::optional<std::vector<std::uint8_t>> R2007Writer::TryRecopy(
    std::span<const std::uint8_t> source, Diagnostics& diags) {

    const auto version = ParseVersionSignature(
        std::string_view(reinterpret_cast<const char*>(source.data()), 6));
    if (version != DwgVersion::kAc1021) return std::nullopt;

    auto parsed = ContainerR2007::TryParse(source, diags);
    if (!parsed) return std::nullopt;

    const auto pedata = compression::DeinterleaveRs(
        source, 0x80, kHeaderRsFactor, compression::kRsSystem);
    if (pedata.size() < kCheckBlockSize + 3) {
        diags.Warn("R2007 recopy: 节头部 RS 载荷过短");
        return std::nullopt;
    }
    const HeaderCheckBlock check = ParseCheckBlock(pedata);

    std::array<std::uint8_t, kMetadataSize> meta{};
    if (check.compr_len < 0) {

        const std::int64_t raw_len = -static_cast<std::int64_t>(check.compr_len);
        if (static_cast<std::size_t>(raw_len) < kMetadataSize ||
            kCheckBlockSize + kMetadataSize > pedata.size()) {
            diags.Warn("R2007 recopy: 节头部原样载荷不足 0x110");
            return std::nullopt;
        }
        std::memcpy(meta.data(), pedata.data() + kCheckBlockSize, kMetadataSize);
    } else {
        const std::size_t avail = std::min<std::size_t>(
            static_cast<std::size_t>(check.compr_len), pedata.size() - kCheckBlockSize);
        const auto r = compression::DecompressAc21(
            std::span<const std::uint8_t>(pedata).subspan(kCheckBlockSize, avail),
            kMetadataSize);
        if (!r) {
            diags.Warn("R2007 recopy: 节头部 LZ77-AC21 解压失败");
            return std::nullopt;
        }
        std::memcpy(meta.data(), r->output.data(), kMetadataSize);
    }

    if (check.compr_len > 0) {
        const auto compr = compression::CompressAc21(meta);
        const auto back = compression::DecompressAc21(compr, kMetadataSize);
        if (!back || !std::equal(back->output.begin(), back->output.end(), meta.begin())) {
            diags.Warn("R2007 recopy: 元数据重压缩往返失败（压缩器谱差）");
            return std::nullopt;
        }
    }

    return std::vector<std::uint8_t>(source.begin(), source.end());
}

}
