#include "dwg/core/format/r2000_second_header.hpp"

#include <algorithm>
#include <cstring>
#include <string>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"

namespace dwg::core::format {
namespace {

using io::BitReader;
using io::BitWriter;

constexpr std::array<std::uint8_t, 8> kJunkR14 = {0x38, 0xEE, 0x5B, 0x84, 0xE4, 0xEF, 0xFA, 0x1F};

constexpr std::uint16_t kDwgVersionRs = 0x691F;
constexpr std::uint16_t kCodepage = 39;
constexpr std::uint8_t kMaintRelVersion = 0x0F;
constexpr std::uint8_t kZeroOneOrThree = 0x01;

struct FixedSlot {
    const char* name;
    bool real;
};
constexpr std::array<FixedSlot, 6> kFixedSlots = {{
    {"Header", true},
    {"Classes", true},
    {"Handles", true},
    {"ObjFreeSpace", false},
    {"Template", false},
    {"AuxHeader", true},
}};

std::vector<std::uint8_t> HandleBytes(std::uint64_t v) {
    if (v == 0) return {0x00};
    std::vector<std::uint8_t> bytes;
    for (std::uint64_t t = v; t != 0; t >>= 8)
        bytes.push_back(static_cast<std::uint8_t>(t & 0xFF));
    std::reverse(bytes.begin(), bytes.end());
    return bytes;
}

std::optional<std::size_t> FindSentinel(std::span<const std::uint8_t> data, std::size_t from,
                                       const std::array<std::uint8_t, 16>& sentinel) {
    if (data.size() < sentinel.size() || from > data.size() - sentinel.size()) return std::nullopt;
    for (std::size_t i = from; i + sentinel.size() <= data.size(); ++i) {
        if (std::memcmp(data.data() + i, sentinel.data(), sentinel.size()) == 0) return i;
    }
    return std::nullopt;
}

}

std::optional<std::size_t> FindR2000SecondHeader(std::span<const std::uint8_t> source) {
    return FindSentinel(source, 0, kR2000SecondHeaderBegin);
}

std::optional<R2000SecondHeader> TryParseR2000SecondHeader(std::span<const std::uint8_t> source,
                                                           std::size_t begin_offset,
                                                           std::string* why) {
    const auto fail = [why](std::string message) -> std::optional<R2000SecondHeader> {
        if (why != nullptr) *why = std::move(message);
        return std::nullopt;
    };
    if (begin_offset + kR2000SecondHeaderBegin.size() > source.size())
        return fail("二级头起点越界");
    if (std::memcmp(source.data() + begin_offset, kR2000SecondHeaderBegin.data(),
                    kR2000SecondHeaderBegin.size()) != 0)
        return fail("BEGIN 哨兵不匹配");

    R2000SecondHeader out;
    try {
        BitReader br(source);
        br.SeekBits(static_cast<std::int64_t>(begin_offset) * 8);
        for (std::size_t i = 0; i < kR2000SecondHeaderBegin.size(); ++i) (void)br.ReadRC();
        out.size_field = br.ReadRL();
        out.self_address = br.ReadBL();
        for (auto& b : out.signature) b = br.ReadRC();
        out.maint_rel_version = br.ReadRC();
        out.zero_one_or_three = br.ReadRC();
        out.dwg_version_rs = br.ReadRS();
        out.codepage = br.ReadRS();

        const std::int16_t num_sections = br.ReadBS();
        if (num_sections < 0 || num_sections > 64)
            return fail("节数越界: ns=" + std::to_string(num_sections) +
                        " size=" + std::to_string(out.size_field) +
                        " self=" + std::to_string(out.self_address) +
                        " maint=" + std::to_string(out.maint_rel_version) +
                        " zot=" + std::to_string(out.zero_one_or_three) +
                        " dwgver=0x" + std::to_string(out.dwg_version_rs) +
                        " cp=" + std::to_string(out.codepage));
        out.sections.reserve(static_cast<std::size_t>(num_sections));
        for (std::int16_t i = 0; i < num_sections; ++i) {
            R2000SecondHeaderSection s;
            s.number = br.ReadRC();
            s.address = br.ReadBL();
            s.size = br.ReadBL();
            s.name = (s.number >= 0 && s.number < static_cast<int>(kFixedSlots.size()))
                         ? kFixedSlots[static_cast<std::size_t>(s.number)].name
                         : std::string("?");
            s.real = (s.number >= 0 && s.number < static_cast<int>(kFixedSlots.size()))
                         ? kFixedSlots[static_cast<std::size_t>(s.number)].real
                         : false;
            out.sections.push_back(std::move(s));
        }

        const std::int16_t num_handles = br.ReadBS();
        if (num_handles < 0 || num_handles > static_cast<std::int16_t>(kR2000SecondHeaderHandleCount))
            return fail("控制句柄数越界");
        for (std::int16_t i = 0; i < num_handles; ++i) {
            const auto len = br.ReadRC();
            const auto nr = br.ReadRC();
            if (len > 8) return fail("控制句柄字节数超 8");
            std::uint64_t v = 0;
            for (std::uint8_t k = 0; k < len; ++k) v = (v << 8) | br.ReadRC();
            if (nr < kR2000SecondHeaderHandleCount) out.handles[nr] = v;
        }

        br.AlignByte();
        out.crc = br.ReadRS();
        for (std::size_t i = 0; i < kJunkR14.size(); ++i) (void)br.ReadRC();
        for (std::size_t i = 0; i < kR2000SecondHeaderEnd.size(); ++i) {
            const std::uint8_t b = br.ReadRC();
            if (b != kR2000SecondHeaderEnd[i]) return fail("END 哨兵不匹配");
        }
        out.total_bytes = static_cast<std::size_t>(br.BytePosition()) - begin_offset;
    } catch (const std::exception& ex) {
        return fail(std::string("二级头解不动: ") + ex.what());
    }
    if (why != nullptr) why->clear();
    return out;
}

std::vector<std::uint8_t> BuildR2000SecondHeader(
    const std::vector<R2000SecondHeaderSection>& sections, std::uint32_t self_address,
    const std::array<std::uint64_t, kR2000SecondHeaderHandleCount>& handles) {
    BitWriter w;
    for (const std::uint8_t b : kR2000SecondHeaderBegin) w.WriteRC(b);
    const std::size_t size_field_off = w.BytePosition();
    w.WriteRL(0);
    w.WriteBL(self_address);

    for (const char c : std::string_view{"AC1015"}) w.WriteRC(static_cast<std::uint8_t>(c));
    for (int i = 6; i < 11; ++i) w.WriteRC(0);
    w.WriteRC(kMaintRelVersion);
    w.WriteRC(kZeroOneOrThree);
    w.WriteRS(kDwgVersionRs);
    w.WriteRS(kCodepage);

    w.WriteBS(static_cast<std::int16_t>(kFixedSlots.size()));
    for (std::size_t slot = 0; slot < kFixedSlots.size(); ++slot) {
        w.WriteRC(static_cast<std::uint8_t>(slot));
        const R2000SecondHeaderSection* found = nullptr;
        for (const auto& s : sections)
            if (s.number == static_cast<int>(slot)) {
                found = &s;
                break;
            }
        if (kFixedSlots[slot].real && found != nullptr) {
            w.WriteBL(found->address);
            w.WriteBL(found->size);
        } else {
            w.WriteBL(0);
            w.WriteBL(0);
        }
    }

    w.WriteBS(static_cast<std::int16_t>(kR2000SecondHeaderHandleCount));
    for (std::size_t i = 0; i < kR2000SecondHeaderHandleCount; ++i) {
        const std::vector<std::uint8_t> bytes = HandleBytes(handles[i]);
        w.WriteRC(static_cast<std::uint8_t>(bytes.size()));
        w.WriteRC(static_cast<std::uint8_t>(i));
        for (const std::uint8_t b : bytes) w.WriteRC(b);
    }

    w.AlignByte();

    w.WriteCrc16DwgFrom(size_field_off);

    for (const std::uint8_t b : kJunkR14) w.WriteRC(b);
    for (const std::uint8_t b : kR2000SecondHeaderEnd) w.WriteRC(b);

    std::vector<std::uint8_t> data = w.Take();

    const std::uint32_t size =
        static_cast<std::uint32_t>(data.size() - size_field_off - kR2000SecondHeaderEnd.size());
    data[size_field_off + 0] = static_cast<std::uint8_t>(size & 0xFF);
    data[size_field_off + 1] = static_cast<std::uint8_t>((size >> 8) & 0xFF);
    data[size_field_off + 2] = static_cast<std::uint8_t>((size >> 16) & 0xFF);
    data[size_field_off + 3] = static_cast<std::uint8_t>((size >> 24) & 0xFF);
    return data;
}

}
