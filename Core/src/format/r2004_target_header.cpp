#include "dwg/core/format/r2004_target_header.hpp"

#include <array>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/objects/object_head_writer.hpp"

namespace dwg::core::format {
namespace {

constexpr std::uint32_t kAc1018MaintRel = 0x68;
constexpr std::int16_t kTypeDictionary = 0x2A;
constexpr std::int32_t kMaxDictionaryItems = 1000000;

void PutU32Le(std::uint8_t* p, std::uint32_t v) {
    p[0] = static_cast<std::uint8_t>(v & 0xFF);
    p[1] = static_cast<std::uint8_t>((v >> 8) & 0xFF);
    p[2] = static_cast<std::uint8_t>((v >> 16) & 0xFF);
    p[3] = static_cast<std::uint8_t>((v >> 24) & 0xFF);
}

constexpr std::array<std::uint8_t, 20> kPlainTail{
    0x41, 0x34, 0xF7, 0x4D, 0xBA, 0xF3, 0x70, 0x1C, 0x8F, 0xFA,
    0x8E, 0xE8, 0x66, 0x1D, 0x83, 0x86, 0x83, 0xE8, 0x0F, 0xA0};

std::vector<std::uint8_t> HexToBytes(std::string_view hex) {
    const auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        return -1;
    };
    std::vector<std::uint8_t> out;
    out.reserve(hex.size() / 2);
    for (std::size_t i = 0; i + 1 < hex.size(); i += 2) {
        const int hi = nibble(hex[i]);
        const int lo = nibble(hex[i + 1]);
        if (hi < 0 || lo < 0) break;
        out.push_back(static_cast<std::uint8_t>((hi << 4) | lo));
    }
    return out;
}

std::optional<std::size_t> SkipMsField(std::span<const std::uint8_t> frame) {
    std::size_t pos = 0;
    for (int shift = 0; shift <= 15; shift += 15) {
        if (pos + 2 > frame.size()) return std::nullopt;
        const std::uint16_t w = static_cast<std::uint16_t>(frame[pos] | (frame[pos + 1] << 8));
        pos += 2;
        if ((w & 0x8000) == 0) return pos;
    }
    return std::nullopt;
}

bool DeriveDictionaryEntries(std::span<const std::uint8_t> objects, std::size_t offset,
                             DwgVersion source, NodDictionaryHandles* out) {
    if (offset >= objects.size()) return false;
    const auto frame = objects.subspan(offset);
    const auto ms_len = SkipMsField(frame);
    if (!ms_len) return false;
    const std::size_t type_byte = offset + *ms_len;
    try {
        io::BitReader br(objects, type_byte);
        const std::int16_t raw = br.ReadBS();
        if (raw != kTypeDictionary) return false;
        const std::int64_t handle_stream_bit =
            static_cast<std::int64_t>(type_byte) * 8 + br.ReadRL();
        const std::int64_t body_bit = br.BitPosition();

        objects::ObjectHead head;
        std::string why;
        if (!objects::TryParseObjectHead(objects, body_bit, source, &head, &why)) return false;

        io::BitReader db(objects);
        db.SeekBits(head.body_start_bit);
        const std::int32_t num_items = db.ReadBL();
        if (num_items < 0 || num_items > kMaxDictionaryItems) return false;
        (void)db.ReadBS();
        (void)db.ReadRC();
        std::vector<std::string> keys;
        keys.reserve(static_cast<std::size_t>(num_items));
        for (std::int32_t i = 0; i < num_items; ++i) keys.push_back(db.ReadTV());

        if (db.BitPosition() != handle_stream_bit) return false;

        io::BitReader hb(objects);
        hb.SeekBits(handle_stream_bit);
        (void)hb.ReadHandle();
        for (std::int32_t i = 0; i < head.num_reactors; ++i) (void)hb.ReadHandle();
        (void)hb.ReadHandle();
        for (std::int32_t i = 0; i < num_items; ++i) {
            const auto ref = hb.ReadHandle();
            if (ref.value == 0) continue;
            if (keys[static_cast<std::size_t>(i)] == "ACAD_COLOR") out->color = ref.value;
            else if (keys[static_cast<std::size_t>(i)] == "ACAD_MATERIAL") out->material = ref.value;
        }
        return true;
    } catch (const io::BitStreamError&) {
        return false;
    }
}

}

std::vector<std::uint8_t> BuildR2004HeaderTemplate(DwgVersion target) {
    std::vector<std::uint8_t> header(0x100, 0);
    const auto sig = VersionSignature(target);
    if (sig.size() >= 6) std::memcpy(header.data(), sig.data(), 6);
    if (target == DwgVersion::kAc1024) header[0x0B] = 0x06;
    else if (target == DwgVersion::kAc1027) header[0x0B] = 0x69;
    else if (target == DwgVersion::kAc1032) header[0x0B] = 0x00;
    else header[0x0B] = static_cast<std::uint8_t>(kAc1018MaintRel);
    header[0x0C] = 3;
    header[0x11] = 0x21;
    header[0x12] = target == DwgVersion::kAc1032 ? 0x00 : 0xFF;
    header[0x13] = 0x27;
    header[0x28] = 0x80;

    std::array<std::uint8_t, 128> dec{};
    std::memcpy(dec.data(), "AcFssFcAJMB", 11);
    PutU32Le(dec.data() + 0x10, 108);
    PutU32Le(dec.data() + 0x14, 4);
    PutU32Le(dec.data() + 0x24, 1);
    PutU32Le(dec.data() + 0x44, 0x20);
    PutU32Le(dec.data() + 0x48, 0x80);
    PutU32Le(dec.data() + 0x4C, 0x40);
    std::memcpy(dec.data() + 0x6C, kPlainTail.data(), kPlainTail.size());

    std::uint32_t seed = 1;
    for (std::size_t i = 0; i < dec.size(); ++i) {
        seed = static_cast<std::uint32_t>(static_cast<std::uint64_t>(seed) * 0x343FD + 0x269EC3);
        header[0x80 + i] = static_cast<std::uint8_t>(dec[i] ^ (seed >> 16));
    }
    return header;
}

int AddMissingR2004InfoSections(std::vector<BuildSection>& sections) {
    int added = 0;
    struct Canon {
        const char* name;
        std::string_view hex;
    };

    static constexpr Canon kCanon[] = {
        {"AcDb:FileDepList",
         "0100000009000000416361643a54657874020000001a000000433a5c57494e444f57535c666f"
         "6e74735c617269616c2e747466000000000000000000000000000000004786f46ac4f50f0000"
         "00050000001c000000433a5c57494e444f57535c666f6e74735c617269616c62692e747466"
         "000000000000000000000000000000004786f46ad4100b00000001000000"},
        {"AcDb:AppInfo",
         "1000417070496e666f446174614c697374000200000005003430303100a8003c50726f6475"
         "6374496e666f726d6174696f6e206e616d65203d224f44412053444b2220436f6d70616e79"
         "4e616d65203d20224f70656e2044657369676e20416c6c69616e636522206275696c645f76"
         "657273696f6e3d22302e30222072656769737472795f76657273696f6e3d2232372e312220"
         "696e7374616c6c5f69645f737472696e673d224f4441222072656769737472795f6c6f63"
         "616c6549443d2231303333222f3e0013005465696768612852292032372e312e302e3000"},
        {"AcDb:Preview",
         "1f256d07d43628289d57ca3f9d44102b0100000000e0da92f82bc9d7d762a835c062bbefd4"},
        {"AcDb:SummaryInfo",
         "01000001000001000001000001000009007a6f755f6368616f000100000100000000000000"
         "000000da7f25005c4a5b00bc8e25001874460300000000000000000000"},
        {"AcDb:RevHistory", "000000000000000000000000"},
    };
    for (const auto& canon : kCanon) {
        bool present = false;
        for (const auto& s : sections) {
            if (s.name == canon.name) {
                present = true;
                break;
            }
        }
        if (present) continue;
        BuildSection s;
        s.name = canon.name;
        s.content = HexToBytes(canon.hex);
        sections.push_back(std::move(s));
        ++added;
    }
    return added;
}

NodDictionaryHandles FindNodSubDictionaryHandles(
    std::span<const std::uint8_t> objects,
    std::span<const std::pair<std::uint64_t, std::uint32_t>> handle_pairs,
    DwgVersion source) {
    NodDictionaryHandles out;
    if (objects.empty() || handle_pairs.empty() || IsR2010Plus(source)) return out;
    for (const auto& [handle, offset] : handle_pairs) {
        (void)handle;
        if (!DeriveDictionaryEntries(objects, offset, source, &out)) continue;
        if (out.color != 0 && out.material != 0) break;
    }
    return out;
}

}
