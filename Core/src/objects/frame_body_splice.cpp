#include "dwg/core/objects/frame_body_splice.hpp"

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/object_frame_rekey.hpp"

namespace dwg::core::objects {
namespace {

std::uint32_t ReadMsAt(std::span<const std::uint8_t> data, std::size_t* consumed) {
    std::uint32_t result = 0;
    std::size_t p = 0;
    *consumed = 0;
    for (int shift = 0; shift <= 15; shift += 15) {
        if (p + 2 > data.size()) return 0;
        const std::uint16_t w = static_cast<std::uint16_t>(data[p] | (data[p + 1] << 8));
        p += 2;
        if ((w & 0x8000) == 0) {
            result |= static_cast<std::uint32_t>(w) << shift;
            *consumed = p;
            return result;
        }
        result |= static_cast<std::uint32_t>(w & 0x7FFF) << shift;
    }
    *consumed = p;
    return result;
}

}

bool TryReemitFrameSlot(std::span<const std::uint8_t> frame, std::int64_t slot_bit,
                        int old_bits, std::span<const std::uint8_t> new_enc, int new_bits,
                        std::vector<std::uint8_t>* out, std::string* why) {
    out->assign(frame.begin(), frame.end());
    why->clear();
    if (old_bits <= 0 || new_bits <= 0) {
        *why = "槽宽不可信（原 " + std::to_string(old_bits) + " 位 / 新 " +
               std::to_string(new_bits) + " 位）";
        return false;
    }
    const auto enc_bits = static_cast<std::int64_t>(new_enc.size()) * 8;
    if (new_bits > enc_bits) {
        *why = "新值编码只有 " + std::to_string(enc_bits) + " 位，不够 " +
               std::to_string(new_bits) + " 位";
        return false;
    }
    if (new_bits == old_bits) {

        for (int i = 0; i < new_bits; ++i) {
            const int bit = (new_enc[static_cast<std::size_t>(i >> 3)] >> (7 - (i & 7))) & 1;
            WriteBitsBE(*out, static_cast<int>(slot_bit) + i,
                        static_cast<std::uint64_t>(bit), 1);
        }
        FinalizeFrameCrc(out);
        return true;
    }
    const std::int64_t delta = new_bits - old_bits;
    if (delta % 8 != 0) {
        *why = "位宽差 " + std::to_string(delta) + " 位非整字节 ⇒ MS 无法表达新长度";
        return false;
    }
    if (frame.size() < 6) {
        *why = "帧短于「MS + 头 + CRC」";
        return false;
    }
    std::size_t ms_consumed = 0;
    const std::uint32_t ms = ReadMsAt(frame, &ms_consumed);
    if (ms == 0 || ms_consumed + ms + 2 != frame.size()) {
        *why = "帧界与 MS 自描述不符（MS=" + std::to_string(ms) + "，帧 " +
               std::to_string(frame.size()) + " B，MS 占 " + std::to_string(ms_consumed) +
               " B）";
        return false;
    }
    const std::int64_t after_ms_bit = static_cast<std::int64_t>(ms_consumed) * 8;

    std::int64_t bs_width = 0;
    {
        io::BitReader br(frame);
        br.SeekBits(after_ms_bit);
        (void)br.ReadBS();
        bs_width = br.BitPosition() - after_ms_bit;
    }
    const std::int64_t rl_bit = after_ms_bit + bs_width;
    if (rl_bit + 32 > static_cast<std::int64_t>(frame.size()) * 8) {
        *why = "帧头里放不下 RL bitsize";
        return false;
    }
    std::int64_t bitsize = 0;
    {
        io::BitReader br(frame);
        br.SeekBits(rl_bit);
        bitsize = static_cast<std::int64_t>(br.ReadRL());
    }
    const std::int64_t data_bit = rl_bit + 32;
    const std::int64_t body_end_bit = static_cast<std::int64_t>(frame.size() - 2) * 8;
    if (slot_bit < data_bit) {
        *why = "槽位 " + std::to_string(slot_bit) + " 落在帧头里（数据区起 " +
               std::to_string(data_bit) + "）⇒ 头内槽不接整帧重排";
        return false;
    }
    if (slot_bit + old_bits > body_end_bit) {
        *why = "槽位 [" + std::to_string(slot_bit) + "," +
               std::to_string(slot_bit + old_bits) + ") 越出帧体（末 " +
               std::to_string(body_end_bit) + "）";
        return false;
    }
    const std::int64_t new_bitsize = bitsize + delta;
    if (new_bitsize <= 0 || new_bitsize > 0xFFFFFFFFll) {
        *why = "重排后 RL bitsize " + std::to_string(new_bitsize) + " 越出 32 位射程";
        return false;
    }
    const std::int64_t new_ms = static_cast<std::int64_t>(ms) + delta / 8;
    if (new_ms <= 0 || new_ms >= 0x8000) {
        *why = "重排后帧体 " + std::to_string(new_ms) + " B 超出 MS 单字射程";
        return false;
    }
    io::BitWriter w;
    w.WriteMS(static_cast<std::uint32_t>(new_ms));
    w.CopyBitsFrom(frame, after_ms_bit, rl_bit - after_ms_bit);
    w.WriteRL(static_cast<std::uint32_t>(new_bitsize));
    w.CopyBitsFrom(frame, data_bit, slot_bit - data_bit);
    w.CopyBitsFrom(new_enc, 0, new_bits);
    w.CopyBitsFrom(frame, slot_bit + old_bits,
                   body_end_bit - (slot_bit + old_bits));
    w.AlignByte();
    std::vector<std::uint8_t> buf = w.Take();
    const std::size_t expect = ms_consumed + static_cast<std::size_t>(new_ms);
    if (buf.size() != expect) {
        *why = "重排装配出 " + std::to_string(buf.size()) + " B ≠ 预算 " +
               std::to_string(expect) + " B（位装配自相矛盾）";
        return false;
    }
    buf.resize(buf.size() + 2, 0);
    FinalizeFrameCrc(&buf);
    *out = std::move(buf);
    return true;
}

}
