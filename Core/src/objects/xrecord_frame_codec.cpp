#include "dwg/core/objects/xrecord_frame_codec.hpp"

#include <utility>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/entity_common_section.hpp"
#include "dwg/core/objects/object_frame_rekey.hpp"

namespace dwg::core::objects {
namespace {

std::int64_t BlBitWidth(std::int64_t v) {
    if (v == 0) return 2;
    if (v <= 255) return 10;
    if (v == 256) return 18;
    return 34;
}

}

bool AppendXRecordStringItem(std::span<const std::uint8_t> objects,
                             std::uint64_t ms_start, std::uint64_t frame_end,
                             DwgVersion version, std::int16_t code, const std::string& text,
                             std::vector<std::uint8_t>* out, std::string* why) {
    const auto fail = [why](std::string message) {
        if (why != nullptr) *why = std::move(message);
        return false;
    };
    if (IsR2010Plus(version)) {
        return fail("R2010+ 帧长形（BOT/UMC）不在射程");
    }
    if (frame_end <= ms_start + 4 || frame_end > objects.size()) {
        return fail("XRECORD 帧界不合");
    }

    io::BitReader br(objects, 0);
    br.SeekBits(static_cast<std::int64_t>(ms_start) * 8);
    const std::uint32_t ms = br.ReadMS();
    if (ms >= 0x8000) return fail("MS 4 字节转义形不在射程");
    const std::int64_t ms_end_bit = br.BitPosition();
    (void)br.ReadBS();
    const std::int64_t rl_bit = br.BitPosition();
    const std::uint32_t rl = br.ReadRL();
    const std::int64_t rl_end_bit = br.BitPosition();
    (void)br.ReadHandle();
    for (int guard = 0; guard < 4096; ++guard) {
        const std::int16_t size = br.ReadBS();
        if (size <= 0) break;
        (void)br.ReadHandle();
        for (std::int16_t i = 0; i < size; ++i) (void)br.ReadRC();
    }
    if (br.ReadBL() > 100000) return fail("XRECORD 帧 reactors 越界");
    if (IsR2004Plus(version)) (void)br.ReadB();
    if (static_cast<std::uint16_t>(version) >=
        static_cast<std::uint16_t>(DwgVersion::kAc1027)) {
        (void)br.ReadB();
    }
    const std::int64_t xdata_size_bit = br.BitPosition();
    const std::int64_t xdata_size = br.ReadBL();
    if (xdata_size < 0 || xdata_size > 100000) return fail("xdata_size 越界");
    const std::int64_t xdata_field_end = xdata_size_bit + BlBitWidth(xdata_size);
    const std::int64_t resbufs_end_bit = xdata_field_end + xdata_size * 8;
    (void)br.ReadBS();

    EntityCommonSection sec{};
    sec.ms_consumed = 2;
    sec.ms_size = ms;
    sec.r2010_umc_len = 0;
    sec.bitsize = rl;
    const std::int64_t hs =
        EntityHandleStreamStartBit(objects, ms_start, sec, version);
    const std::int64_t crc_pos = static_cast<std::int64_t>(frame_end) - 2;
    if (hs <= resbufs_end_bit || resbufs_end_bit > crc_pos * 8) {
        return fail("resbufs 末越出句柄流/CRC 界（放宽档帧不在射程）");
    }
    if (rl != static_cast<std::uint32_t>(hs - ms_end_bit)) {
        return fail("RL 计锚与读侧锚不互证（rl=" + std::to_string(rl) + "）");
    }

    const bool unicode = IsR2007Plus(version);
    const std::int64_t len = static_cast<std::int64_t>(text.size()) + 1;
    std::vector<std::uint8_t> item;
    auto push_rs = [&item](std::uint16_t v) {
        item.push_back(static_cast<std::uint8_t>(v & 0xFF));
        item.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
    };
    push_rs(static_cast<std::uint16_t>(code));
    push_rs(static_cast<std::uint16_t>(len));
    if (unicode) {
        push_rs(0);
        for (const char c : text) {
            push_rs(static_cast<std::uint16_t>(static_cast<std::uint8_t>(c)));
        }
    } else {
        item.push_back(0);
        for (const char c : text) item.push_back(static_cast<std::uint8_t>(c));
        item.push_back(0);
    }
    const std::int64_t item_bytes = static_cast<std::int64_t>(item.size());
    if (xdata_size + item_bytes >= 0x8000) {
        return fail("追加后 xdata_size 越出 BL 单字节射程");
    }

    const std::int64_t field_delta =
        BlBitWidth(xdata_size + item_bytes) - BlBitWidth(xdata_size);
    const std::int64_t rl_new =
        static_cast<std::int64_t>(rl) + item_bytes * 8 + field_delta;
    const std::int64_t ms_new =
        static_cast<std::int64_t>(ms) + item_bytes + field_delta / 8;
    const std::int64_t xdata_new = xdata_size + item_bytes;
    if (rl_new >= 0x80000000LL || ms_new >= 0x8000) {
        return fail("涨帧后 RL/MS 越出 2 字节射程");
    }

    io::BitWriter w;
    w.WriteMS(static_cast<std::uint32_t>(ms_new));
    w.CopyBitsFrom(objects, ms_end_bit, rl_bit - ms_end_bit);
    w.WriteRL(static_cast<std::uint32_t>(rl_new));
    w.CopyBitsFrom(objects, rl_end_bit, xdata_size_bit - rl_end_bit);
    w.WriteBL(static_cast<std::uint32_t>(xdata_new));
    w.CopyBitsFrom(objects, xdata_field_end, resbufs_end_bit - xdata_field_end);
    w.WriteRawBytes(item);
    w.CopyBitsFrom(objects, resbufs_end_bit, crc_pos * 8 - resbufs_end_bit);
    w.AlignByte();
    auto body = w.Take();
    if (body.size() != 2 + static_cast<std::size_t>(ms_new)) {
        return fail("位装配自相矛盾（出 " + std::to_string(body.size()) + " B，预算 " +
                    std::to_string(2 + static_cast<std::size_t>(ms_new)) + " B）");
    }
    body.resize(body.size() + 2, 0);
    FinalizeFrameCrc(&body);
    *out = std::move(body);
    return true;
}

}
