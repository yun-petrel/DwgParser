#include "dwg/core/objects/xdic_slot_inject.hpp"

#include <cstring>

#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/object_frame_rekey.hpp"

namespace dwg::core::objects {
namespace {

inline bool GetBitAt(const std::uint8_t* bytes, std::int64_t bit) {
    return ((bytes[bit >> 3] >> (7 - static_cast<int>(bit & 7))) & 1) != 0;
}

inline std::int64_t ReadBitsAt(const std::uint8_t* bytes, std::int64_t start, int count) {
    std::int64_t v = 0;
    for (int byte_idx = 0; byte_idx * 8 < count; ++byte_idx) {
        const int width = std::min(8, count - byte_idx * 8);
        std::int64_t byte_val = 0;
        for (int k = 0; k < width; ++k)
            byte_val = (byte_val << 1) |
                       (GetBitAt(bytes, start + byte_idx * 8 + k) ? 1 : 0);
        v |= byte_val << (byte_idx * 8);
    }
    return v;
}

constexpr std::int64_t kFail = -1;

std::int64_t SkipHandleBits(const std::uint8_t* bytes, std::int64_t p, std::int64_t limit) {
    if (p + 8 > limit) return kFail;
    const int counter = static_cast<int>(ReadBitsAt(bytes, p, 8)) & 0x0F;
    if (counter > 8) return kFail;
    const std::int64_t q = p + 8 + static_cast<std::int64_t>(counter) * 8;
    return q <= limit ? q : kFail;
}

std::int64_t SkipEedBits(const std::uint8_t* bytes, std::int64_t p, std::int64_t limit) {
    while (true) {
        if (p + 2 > limit) return kFail;
        const int code = static_cast<int>(ReadBitsAt(bytes, p, 2));
        p += 2;
        if (code == 2) return p;
        std::int64_t size;
        if (code == 0) {
            if (p + 16 > limit) return kFail;
            size = ReadBitsAt(bytes, p, 16);
            p += 16;
            if (size == 0) return p;
        } else if (code == 1) {
            if (p + 8 > limit) return kFail;
            size = ReadBitsAt(bytes, p, 8);
            p += 8;
        } else {
            size = 256;
        }
        p = SkipHandleBits(bytes, p, limit);
        if (p < 0) return kFail;
        p += size * 8;
        if (p > limit) return kFail;
    }
}

std::int64_t ReadBLBits(const std::uint8_t* bytes, std::int64_t* p, std::int64_t limit) {
    if (*p + 2 > limit) return kFail;
    const int code = static_cast<int>(ReadBitsAt(bytes, *p, 2));
    *p += 2;
    if (code == 2) return 0;
    if (code == 3) return 256;
    if (code == 1) {
        if (*p + 8 > limit) return kFail;
        const std::int64_t narrow = ReadBitsAt(bytes, *p, 8);
        *p += 8;
        return narrow;
    }
    if (*p + 32 > limit) return kFail;
    const std::int64_t wide = ReadBitsAt(bytes, *p, 32);
    *p += 32;
    return wide;
}

}

std::optional<std::vector<std::uint8_t>> AddXdicSlot(std::span<const std::uint8_t> frame,
                                                     std::int64_t frame_start_abs,
                                                     std::int64_t rl_abs, std::uint64_t dict_handle,
                                                     std::string* why) {
    const auto fail = [&](const std::string& reason) {
        if (why != nullptr) *why = reason;
        return std::nullopt;
    };
    if (frame.size() < 6) return fail("帧过短");
    const std::int64_t limit = (static_cast<std::int64_t>(frame.size()) - 2) * 8;
    const std::int64_t rl_rel = rl_abs - frame_start_abs;
    if (rl_rel < 0 || rl_rel + 32 > limit)
        return fail("RL 位置越界（rl_rel=" + std::to_string(rl_rel) +
                    "，len=" + std::to_string(frame.size()) + "）");
    const std::uint8_t* bytes = frame.data();

    std::int64_t p = rl_rel + 32;
    p = SkipHandleBits(bytes, p, limit);
    if (p < 0) return fail("own 句柄跳读失败");
    p = SkipEedBits(bytes, p, limit);
    if (p < 0) return fail("EED 跳读失败");

    const std::int64_t nr = ReadBLBits(bytes, &p, limit);
    if (nr < 0) return fail("num_reactors 读失败");
    const std::int64_t xdic_bit = p;
    if (xdic_bit >= limit) return fail("is_xdic_missing 越界");
    if (!GetBitAt(bytes, xdic_bit)) return fail("is_xdic_missing 已为 0");

    const std::int64_t rl_value = ReadBitsAt(bytes, rl_rel, 32);
    const std::int64_t hs_rel = 16 + rl_value;
    if (hs_rel <= xdic_bit || hs_rel + 8 > limit)
        return fail("RL 反推句柄流起点越界（hs_rel=" + std::to_string(hs_rel) + "）");

    std::int64_t q = SkipHandleBits(bytes, hs_rel, limit);
    if (q < 0) return fail("句柄流 owner 跳读失败");
    for (std::int64_t i = 0; i < nr; ++i) {
        q = SkipHandleBits(bytes, q, limit);
        if (q < 0) return fail("句柄流 reactor#" + std::to_string(i) + " 跳读失败");
    }

    int dict_bytes = 0;
    for (std::uint64_t v = dict_handle; v != 0; v >>= 8) ++dict_bytes;
    if (dict_bytes == 0) dict_bytes = 1;
    if (dict_bytes > 8) return fail("dict 句柄宽度超 8 字节");
    io::BitWriter w;
    w.CopyBitsFrom(frame, 0, xdic_bit);
    w.WriteB(false);
    w.CopyBitsFrom(frame, xdic_bit + 1, q - xdic_bit - 1);
    w.WriteHandleRef(3, dict_handle);
    w.CopyBitsFrom(frame, q, limit - q);
    w.AlignByte();
    auto content = w.Take();

    const int new_len = static_cast<int>(content.size()) + 2;
    const int ms = new_len - 4;
    if (ms < 0 || ms >= 0x8000)
        return fail("MS 越界（帧长 " + std::to_string(new_len) + "）");
    content[0] = static_cast<std::uint8_t>(ms & 0xFF);
    content[1] = static_cast<std::uint8_t>((ms >> 8) & 0x7F);

    std::vector<std::uint8_t> outb(content.size() + 2);
    std::memcpy(outb.data(), content.data(), content.size());
    FinalizeFrameCrc(&outb);
    return outb;
}

std::optional<std::vector<std::uint8_t>> AddXdicSlotFromFrame(
    std::span<const std::uint8_t> frame, std::int64_t rl_abs, std::uint64_t dict_handle,
    std::string* why) {
    return AddXdicSlot(frame, 0, rl_abs, dict_handle, why);
}

}
