#include "dwg/core/format/r2004_writer.hpp"

#include <array>
#include <cstring>
#include <set>

#include "dwg/core/compression/crc.hpp"
#include "dwg/core/compression/r2004_checksum.hpp"
#include "dwg/core/format/container_r2004.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::format {
namespace {

constexpr std::uint32_t kSystemSectionType = 0x41630E3B;
constexpr std::uint32_t kInfoSectionType = 0x4163003B;
constexpr std::uint32_t kPageType = 0x4163043B;
constexpr std::uint32_t kPageMaskSeed = 0x4164536B;

void WriteU32Le(std::uint8_t* p, std::uint32_t v) {
    p[0] = static_cast<std::uint8_t>(v & 0xFF);
    p[1] = static_cast<std::uint8_t>((v >> 8) & 0xFF);
    p[2] = static_cast<std::uint8_t>((v >> 16) & 0xFF);
    p[3] = static_cast<std::uint8_t>((v >> 24) & 0xFF);
}

void WriteU64Le(std::uint8_t* p, std::uint64_t v) {
    WriteU32Le(p, static_cast<std::uint32_t>(v & 0xFFFFFFFF));
    WriteU32Le(p + 4, static_cast<std::uint32_t>(v >> 32));
}

std::uint32_t ReadU32At(const std::vector<std::uint8_t>& d, std::size_t off) {
    return static_cast<std::uint32_t>(d[off]) | (static_cast<std::uint32_t>(d[off + 1]) << 8) |
           (static_cast<std::uint32_t>(d[off + 2]) << 16) |
           (static_cast<std::uint32_t>(d[off + 3]) << 24);
}

void LcgXor(std::span<const std::uint8_t> in, std::uint8_t* out) {
    std::uint32_t seed = 1;
    for (std::size_t i = 0; i < in.size(); ++i) {
        seed = static_cast<std::uint32_t>(static_cast<std::uint64_t>(seed) * 0x343FD +
                                          0x269EC3);
        out[i] = static_cast<std::uint8_t>(in[i] ^ (seed >> 16));
    }
}

void ApplySecondHeaderFields(std::array<std::uint8_t, 108>& dec,
                             const SecondHeader& h) {

    std::memcpy(dec.data(), "AcFssFcAJMB", 11);
    WriteU32Le(dec.data() + 0x10, 108);
    WriteU32Le(dec.data() + 0x14, 4);
    WriteU32Le(dec.data() + 0x24, 1);
    WriteU32Le(dec.data() + 0x28, h.last_section_id);
    WriteU64Le(dec.data() + 0x2C, h.last_section_address);
    WriteU64Le(dec.data() + 0x34, h.second_header_address);

    WriteU32Le(dec.data() + 0x40, h.num_sections);
    WriteU32Le(dec.data() + 0x44, 0x20);
    WriteU32Le(dec.data() + 0x48, 0x80);
    WriteU32Le(dec.data() + 0x4C, 0x40);
    WriteU32Le(dec.data() + 0x50, h.section_map_id);
    WriteU64Le(dec.data() + 0x54, h.section_map_address);
    WriteU32Le(dec.data() + 0x5C, h.section_info_id);
    WriteU32Le(dec.data() + 0x60, h.section_array_size);

    WriteU32Le(dec.data() + 0x68, 0);
    WriteU32Le(dec.data() + 0x68, ComputeCrc32(std::span<const std::uint8_t>(dec)));
}

void RebuildDataPageHeader(std::vector<std::uint8_t>& out, std::size_t addr) {
    const std::uint32_t mask = kPageMaskSeed ^ static_cast<std::uint32_t>(addr);
    std::uint32_t h[8];
    for (int k = 0; k < 8; ++k) h[k] = ReadU32At(out, addr + 4 * k) ^ mask;

    const std::uint32_t data_size = h[2];
    if (static_cast<std::uint64_t>(addr) + 32 + data_size > out.size()) return;
    const std::uint32_t data_crc = compression::ComputeR2004Checksum(
        0, std::span<const std::uint8_t>(out).subspan(addr + 32, data_size));
    h[7] = data_crc;
    h[6] = 0;
    std::array<std::uint8_t, 32> plain{};
    for (int k = 0; k < 8; ++k) WriteU32Le(plain.data() + 4 * k, h[k]);
    h[6] = compression::ComputeR2004Checksum(data_crc, plain);
    for (int k = 0; k < 8; ++k) {
        std::array<std::uint8_t, 4> enc{};
        WriteU32Le(enc.data(), h[k] ^ mask);
        std::memcpy(out.data() + addr + 4 * k, enc.data(), 4);
    }
}

void RebuildSystemPageHeader(std::vector<std::uint8_t>& out, std::size_t addr) {
    if (addr + 20 > out.size()) return;
    const std::uint32_t comp_size = ReadU32At(out, addr + 8);
    if (static_cast<std::uint64_t>(addr) + 20 + comp_size > out.size()) return;
    const std::uint32_t cs1 = compression::ComputeR2004Checksum(
        0, std::span<const std::uint8_t>(out).subspan(addr, 20), true);
    const std::uint32_t cs2 = compression::ComputeR2004Checksum(
        cs1, std::span<const std::uint8_t>(out).subspan(addr + 20, comp_size));
    WriteU32Le(out.data() + addr + 16, cs2);
}

void RebuildPageHeaders(std::span<const std::uint8_t> source,
                        std::vector<std::uint8_t>& out,
                        const ContainerR2004& container) {
    std::set<std::uint64_t> addrs;
    for (const auto& e : container.PageMap()) addrs.insert(e.address);
    addrs.insert(container.Header().section_map_address + 0x100);

    for (const auto addr_u64 : addrs) {
        if (addr_u64 + 32 > out.size()) continue;
        const std::size_t addr = static_cast<std::size_t>(addr_u64);
        const std::uint32_t raw0 = ReadU32At(out, addr);
        const std::uint32_t mask = kPageMaskSeed ^ static_cast<std::uint32_t>(addr_u64);
        if ((raw0 ^ mask) == kPageType) {
            RebuildDataPageHeader(out, addr);
        } else if (raw0 == kSystemSectionType || raw0 == kInfoSectionType) {
            RebuildSystemPageHeader(out, addr);
        }
    }
    (void)source;
}

}

std::optional<std::vector<std::uint8_t>> R2004Writer::TryRecopy(
    std::span<const std::uint8_t> source, Diagnostics& diags) {
    if (source.size() < 0x100) return std::nullopt;

    const auto version = ParseVersionSignature(
        std::string_view(reinterpret_cast<const char*>(source.data()), 6));
    if (version == DwgVersion::kUnknown || version == DwgVersion::kAc1021 ||
        !IsR2004Plus(version)) {
        return std::nullopt;
    }

    auto parsed = ContainerR2004::TryParse(source, version, diags);
    if (!parsed) return std::nullopt;
    const SecondHeader& h = parsed->Header();
    if (h.second_header_address < 20 ||
        h.second_header_address + 108 > source.size()) {
        diags.Warn("R2004 recopy: 二级头尾副本地址越界", h.second_header_address);
        return std::nullopt;
    }

    std::vector<std::uint8_t> out(source.begin(), source.end());

    std::array<std::uint8_t, 108> dec{};
    LcgXor(source.subspan(0x80, 108), dec.data());
    ApplySecondHeaderFields(dec, h);
    LcgXor(std::span<const std::uint8_t>(dec), out.data() + 0x80);

    const std::size_t tail = static_cast<std::size_t>(h.second_header_address) - 20;
    for (std::size_t i = 0; i < 20; ++i) out[tail + i] = 0;
    WriteU32Le(out.data() + tail, kSystemSectionType);
    out[tail + 12] = 0x02;
    std::memcpy(out.data() + tail + 20, out.data() + 0x80, 108);

    RebuildPageHeaders(source, out, *parsed);

    return out;
}

}
