#include "dwg/core/objects/r2010_bit_insert.hpp"

#include <algorithm>

#include "dwg/core/compression/crc.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"

namespace dwg::core::objects {
namespace {

bool TryReadMsAt(std::span<const std::uint8_t> data, std::size_t pos, std::size_t* consumed,
                 std::uint32_t* value) {
    std::uint32_t result = 0;
    std::size_t p = pos;
    for (int shift = 0; shift <= 15; shift += 15) {
        if (p + 2 > data.size()) return false;
        const std::uint16_t w = static_cast<std::uint16_t>(data[p] | (data[p + 1] << 8));
        p += 2;
        if ((w & 0x8000) == 0) {
            result |= static_cast<std::uint32_t>(w) << shift;
            *value = result;
            *consumed = p - pos;
            return true;
        }
        result |= static_cast<std::uint32_t>(w & 0x7FFF) << shift;
    }
    *value = result;
    *consumed = p - pos;
    return true;
}

}

bool TryInsertBitInR2010Frame(std::span<const std::uint8_t> frame, std::int64_t insert_bit,
                              bool value, DwgVersion target, std::vector<std::uint8_t>* out,
                              std::string* why, std::int64_t drop_tail_pad_from) {
    const auto fail = [why, out](const char* reason) {
        if (why != nullptr) *why = reason;
        if (out != nullptr) out->clear();
        return false;
    };
    if (out == nullptr) return false;
    out->clear();
    if (!IsR2010Plus(target)) return fail("目标档不是 R2010+（本件只接该帧式）");
    if (frame.size() < 5) return fail("帧过小");

    std::size_t ms_len = 0;
    std::uint32_t ms_size = 0;
    if (!TryReadMsAt(frame, 0, &ms_len, &ms_size) || ms_size == 0) return fail("MS 不可读");

    std::size_t umc_len = 0;
    std::uint64_t umc = 0;
    {
        std::size_t p = ms_len;
        int shift = 0;
        while (p < frame.size()) {
            const std::uint8_t b = frame[p++];
            umc |= static_cast<std::uint64_t>(b & 0x7F) << shift;
            if ((b & 0x80) == 0) break;
            shift += 7;
            if (shift > 63) return fail("UMC 过长");
        }
        umc_len = p - ms_len;
    }

    const std::size_t obj_start = ms_len + umc_len;
    if (obj_start + ms_size + 2 != frame.size())
        return fail("帧界与 MS 自描述不一致（帧式不是 R2010+ 规范形）");

    const std::int64_t total_bits = static_cast<std::int64_t>(frame.size()) * 8;
    const std::int64_t body_start_bit = static_cast<std::int64_t>(obj_start) * 8;
    const std::int64_t crc_bit = total_bits - 16;
    if (insert_bit < body_start_bit || insert_bit > crc_bit)
        return fail("插入位越出帧体（须在 UMC 之后、CRC 之前）");

    io::BitWriter w;
    for (std::size_t i = 0; i < obj_start; ++i) w.WriteRawByte(frame[i]);
    w.CopyBitsFrom(frame, body_start_bit, insert_bit - body_start_bit);
    w.WriteB(value);

    const std::int64_t content_end =
        (drop_tail_pad_from >= 0 && drop_tail_pad_from <= crc_bit) ? drop_tail_pad_from
                                                                  : crc_bit;
    w.CopyBitsFrom(frame, insert_bit, content_end - insert_bit);

    while ((w.BitPosition() & 7) != 0) w.WriteB(true);

    w.WriteRawByte(0);
    w.WriteRawByte(0);
    auto built = w.Take();
    if (built.size() < 3) return fail("重装后字节数不足");

    const std::uint64_t new_ms = built.size() - ms_len - umc_len - 2;
    if (new_ms == 0 || new_ms > 0xFFFFFFFFull) return fail("新 MS 越界");

    const bool ms_ok = (ms_len == 2 && new_ms < 0x8000ull) ||
                       (ms_len == 4 && new_ms < 0x40000000ull);
    if (!ms_ok) return fail("新 MS 宽度越出源 MS 字段（本件不换宽）");
    if (ms_len == 2) {
        built[0] = static_cast<std::uint8_t>(new_ms & 0xFF);
        built[1] = static_cast<std::uint8_t>((new_ms >> 8) & 0xFF);
    } else {
        const std::uint16_t lo =
            static_cast<std::uint16_t>((new_ms & 0x7FFF) | 0x8000);
        const std::uint16_t hi = static_cast<std::uint16_t>(new_ms >> 15);
        built[0] = static_cast<std::uint8_t>(lo & 0xFF);
        built[1] = static_cast<std::uint8_t>(lo >> 8);
        built[2] = static_cast<std::uint8_t>(hi & 0xFF);
        built[3] = static_cast<std::uint8_t>(hi >> 8);
    }

    {
        const std::int64_t src_hs = body_start_bit + static_cast<std::int64_t>(ms_size * 8) -
                                    static_cast<std::int64_t>(umc);
        const std::int64_t new_hs = insert_bit <= src_hs ? src_hs + 1 : src_hs;
        const std::uint64_t new_umc =
            static_cast<std::uint64_t>((static_cast<std::int64_t>(built.size()) - 2) * 8 - new_hs);
        std::size_t p = ms_len;
        std::uint64_t remaining = new_umc;
        for (std::size_t i = 0; i < umc_len; ++i) {
            std::uint8_t b = static_cast<std::uint8_t>(remaining & 0x7F);
            remaining >>= 7;
            if (i + 1 < umc_len) b |= 0x80;
            built[p + i] = b;
        }
        if (remaining != 0) return fail("新 UMC 越出源 UMC 字段宽度");
    }

    const std::uint16_t crc = ComputeCrc16Dwg(
        std::span<const std::uint8_t>(built.data(), built.size() - 2));
    built[built.size() - 2] = static_cast<std::uint8_t>(crc & 0xFF);
    built[built.size() - 1] = static_cast<std::uint8_t>(crc >> 8);

    {
        std::size_t c2 = 0;
        std::uint32_t s2 = 0;
        if (!TryReadMsAt(built, 0, &c2, &s2) || c2 + umc_len + s2 + 2 != built.size()) {
            return fail("重装后帧界自证失败");
        }
    }
    *out = std::move(built);
    return true;
}

}
