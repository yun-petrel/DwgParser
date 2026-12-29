#include "dwg/core/objects/object_frame_rekey.hpp"

#include "dwg/core/compression/crc.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"

namespace dwg::core::objects {

void WriteBitsBE(std::vector<std::uint8_t>& data, int bit_pos, std::uint64_t value, int bits) {
    for (int k = 0; k < bits; ++k) {
        const int i = bit_pos + k;
        const int shift = 7 - (i & 7);
        const int bit = static_cast<int>((value >> (bits - 1 - k)) & 1);
        data[static_cast<std::size_t>(i >> 3)] = static_cast<std::uint8_t>(
            (data[static_cast<std::size_t>(i >> 3)] & ~(1 << shift)) | (bit << shift));
    }
}

namespace {

using io::BitReader;
using io::BitWriter;

std::string Hex64(std::uint64_t v) {
    static const char* kD = "0123456789ABCDEF";
    std::string s;
    do {
        s.insert(s.begin(), kD[v & 0xF]);
        v >>= 4;
    } while (v != 0);
    return s;
}

std::string Hex16(std::uint16_t v) {
    static const char* kD = "0123456789ABCDEF";
    std::string s;
    s.push_back(kD[(v >> 12) & 0xF]);
    s.push_back(kD[(v >> 8) & 0xF]);
    s.push_back(kD[(v >> 4) & 0xF]);
    s.push_back(kD[v & 0xF]);
    return s;
}

[[nodiscard]] bool IsValidCode(int code) noexcept {
    switch (code) {
        case 0: case 2: case 3: case 4: case 5:
        case 6: case 8: case 10: case 12: case 14:
            return true;
        default:
            return false;
    }
}

[[nodiscard]] int HandleByteLength(std::uint64_t value) noexcept {
    int n = 0;
    for (std::uint64_t t = value; t != 0; t >>= 8) ++n;
    return n;
}

[[nodiscard]] std::uint32_t ReadMs(std::span<const std::uint8_t> data, std::size_t& pos) noexcept {
    std::uint32_t result = 0;
    for (int shift = 0; shift <= 15; shift += 15) {
        if (pos + 2 > data.size()) return 0;
        const std::uint16_t w =
            static_cast<std::uint16_t>(data[pos] | (data[pos + 1] << 8));
        pos += 2;
        if ((w & 0x8000) == 0) return result | (static_cast<std::uint32_t>(w) << shift);
        result |= static_cast<std::uint32_t>(w & 0x7FFF) << shift;
    }
    return 0;
}

[[nodiscard]] bool TryReadUmc(std::span<const std::uint8_t> data, std::size_t& pos,
                              std::int64_t& value) noexcept {
    std::uint64_t result = 0;
    for (int shift = 0; shift <= 49; shift += 7) {
        if (pos >= data.size()) return false;
        const std::uint8_t b = data[pos++];
        result |= static_cast<std::uint64_t>(b & 0x7F) << shift;
        if ((b & 0x80) == 0) {
            value = static_cast<std::int64_t>(result);
            return true;
        }
    }
    return false;
}

struct FrameLayout {
    std::int64_t own_bit = 0;
    std::int64_t hs_bit = 0;
    std::int64_t end_bit = 0;
};

[[nodiscard]] bool TryLocate(std::span<const std::uint8_t> frame, DwgVersion version,
                             FrameLayout* layout, std::string* why) {

    if (version != DwgVersion::kAc1018 && version != DwgVersion::kAc1021 &&
        version != DwgVersion::kAc1015 && !IsR2010Plus(version)) {
        *why = "帧版本不在结构化重键射程（AC1015/AC1018/AC1021/R2010+）";
        return false;
    }
    const std::int64_t end_bit = static_cast<std::int64_t>(frame.size() - 2) * 8;
    std::size_t p = 0;
    const std::uint32_t ms = ReadMs(frame, p);
    if (ms == 0 || p + 2 > frame.size() - 2) {
        *why = "MS 解不出帧体长度";
        return false;
    }
    std::int64_t own_bit = 0;
    std::int64_t hs_bit = 0;
    if (IsR2010Plus(version)) {
        std::int64_t hsl = 0;
        if (!TryReadUmc(frame, p, hsl) || hsl <= 0) {
            *why = "R2010+ 帧的 UMC（句柄流位数）解不开";
            return false;
        }
        BitReader br(frame);
        br.SeekBits(static_cast<std::int64_t>(p) * 8);
        (void)br.ReadBOT();
        own_bit = br.BitPosition();
        hs_bit = end_bit - hsl;
    } else {
        BitReader br(frame);
        br.SeekBits(static_cast<std::int64_t>(p) * 8);
        (void)br.ReadBS();
        const std::uint32_t bitsize = br.ReadRL();
        own_bit = br.BitPosition();
        hs_bit = static_cast<std::int64_t>(p) * 8 + static_cast<std::int64_t>(bitsize);
    }
    if (hs_bit < own_bit || hs_bit > end_bit) {
        *why = "句柄流起点越出帧体（own@" + std::to_string(own_bit) + "，hs@" +
               std::to_string(hs_bit) + "，体尾 " + std::to_string(end_bit) + "）";
        return false;
    }
    layout->own_bit = own_bit;
    layout->hs_bit = hs_bit;
    layout->end_bit = end_bit;
    return true;
}

struct RawRef {
    std::int64_t at = 0;
    int code = 0;
    int counter = 0;
    std::uint64_t value = 0;
};

[[nodiscard]] bool TryWalkRefs(std::span<const std::uint8_t> buf, const FrameLayout& layout,
                               std::vector<RawRef>* refs, std::string* why) {
    refs->clear();
    BitReader br(buf);
    br.SeekBits(layout.hs_bit);
    while (layout.end_bit - br.BitPosition() >= 8) {
        const std::int64_t at = br.BitPosition();
        io::HandleReference h;
        try {
            h = br.ReadHandle();
        } catch (const io::BitStreamError& e) {
            *why = std::string("句柄流在 @") + std::to_string(at) + " 解不开：" + e.what();
            return false;
        }
        if (br.BitPosition() > layout.end_bit) {
            *why = std::string("句柄流在 @") + std::to_string(at) + " 越过帧体尾 " +
                   std::to_string(layout.end_bit);
            return false;
        }
        if (!IsValidCode(h.code)) {
            *why = std::string("句柄流在 @") + std::to_string(at) + " 读到非法槽码 " +
                   std::to_string(h.code) + "（形制不在射程）";
            return false;
        }
        RawRef r;
        r.at = at;
        r.code = h.code;
        r.counter = static_cast<int>((br.BitPosition() - at) / 8) - 1;
        r.value = h.value;
        refs->push_back(r);
    }
    return true;
}

[[nodiscard]] bool ValidateFrameAndMap(std::span<const std::uint8_t> frame,
                                       const HandleRekeyMap& map, bool cross_file,
                                       std::string* why) {
    if (frame.size() < 4) {
        *why = "帧短于「体 + 2 字节 CRC」";
        return false;
    }
    const std::size_t body_len = frame.size() - 2;
    const std::uint16_t want = ComputeCrc16Dwg(frame.first(body_len));
    const std::uint16_t have = static_cast<std::uint16_t>(frame[body_len] |
                                                          (frame[body_len + 1] << 8));
    if (want != have) {
        *why = "帧尾 CRC 现值 " + Hex16(have) + " != 本仓重算 " + Hex16(want) +
               "（帧边界或算法不符）";
        return false;
    }

    if (cross_file) return true;
    for (const auto& [src, dst] : map) {
        if (src == 0 || dst == 0 || src == dst) continue;
        if (map.find(dst) != map.end()) {
            *why = "映射链：" + Hex64(src) + " → " + Hex64(dst) + "，而 " + Hex64(dst) +
                   " 又是另一条映射的源（结果依赖字典枚举序）⇒ 本次移植的句柄布局超出当前算法能力";
            return false;
        }
    }
    return true;
}

[[nodiscard]] bool ReadOwnHandle(std::span<const std::uint8_t> frame, const FrameLayout& layout,
                                 io::HandleReference* own, std::string* why) {
    BitReader br(frame);
    br.SeekBits(layout.own_bit);
    try {
        *own = br.ReadHandle();
    } catch (const io::BitStreamError& e) {
        *why = std::string("帧内自句柄解不开：") + e.what();
        return false;
    }
    if (own->code != 0) {
        *why = "帧内自句柄槽码 " + std::to_string(own->code) +
               " 非绝对码（0）⇒ 形制不在结构化重键射程";
        return false;
    }
    return true;
}

[[nodiscard]] std::int64_t OwnSlotBits(std::span<const std::uint8_t> frame,
                                       const FrameLayout& layout) {
    BitReader br(frame);
    br.SeekBits(layout.own_bit);
    (void)br.ReadHandle();
    return br.BitPosition() - layout.own_bit;
}

[[nodiscard]] std::string EncodeWhy(int code, std::uint64_t own, std::uint64_t target) {
    return "相对码 " + std::to_string(code) + " 以自句柄 " + Hex64(own) +
           " 为基表达不出 " + Hex64(target) + "（方向/固定步长不可保）";
}

[[nodiscard]] bool TryEncode(int code, std::uint64_t value, int counter, std::uint64_t new_own,
                             std::uint64_t target, std::uint64_t* encoded, std::string* why) {
    *encoded = 0;
    switch (code) {
        case 0: case 2: case 3: case 4: case 5:
            *encoded = target;
            break;
        case 10:
            if (target < new_own) {
                *why = EncodeWhy(code, new_own, target);
                return false;
            }
            *encoded = target - new_own;
            break;
        case 12:
            if (target > new_own) {
                *why = EncodeWhy(code, new_own, target);
                return false;
            }
            *encoded = new_own - target;
            break;
        case 6:
            if (target != new_own + 1) {
                *why = EncodeWhy(code, new_own, target);
                return false;
            }
            *encoded = value;
            break;
        case 8:
            if (new_own == 0 || target != new_own - 1) {
                *why = EncodeWhy(code, new_own, target);
                return false;
            }
            *encoded = value;
            break;
        case 14:
            if (target != new_own) {
                *why = EncodeWhy(code, new_own, target);
                return false;
            }
            *encoded = value;
            break;
        default:
            *why = "句柄槽码 " + std::to_string(code) + " 不在重编码射程";
            return false;
    }
    const int need = HandleByteLength(*encoded);
    if (need != counter) {
        *why = "重编码值 " + Hex64(*encoded) + "（" + std::to_string(need) + "B）与盘上槽宽 " +
               std::to_string(counter) + "B 不符 ⇒ 不截断、不补零";
        return false;
    }
    return true;
}

[[nodiscard]] int BsBitWidth(std::int16_t value) noexcept {
    const std::uint16_t l = static_cast<std::uint16_t>(value);
    if (l > 256) return 18;
    return (value == 0 || value == 256) ? 2 : 10;
}

}

bool TryRekeyFrame(std::span<const std::uint8_t> frame, DwgVersion version,
                   const HandleRekeyMap& map, bool cross_file,
                   std::vector<std::uint8_t>* out, int* touched, std::string* why) {
    out->assign(frame.begin(), frame.end());
    *touched = 0;
    why->clear();
    if (map.empty()) return true;
    if (!ValidateFrameAndMap(frame, map, cross_file, why)) return false;
    FrameLayout layout;
    if (!TryLocate(frame, version, &layout, why)) return false;

    io::HandleReference own;
    if (!ReadOwnHandle(frame, layout, &own, why)) return false;
    const int own_value_bytes =
        static_cast<int>((OwnSlotBits(frame, layout) - 8) / 8);
    const std::uint64_t old_own = own.value;
    std::uint64_t new_own = old_own;
    if (old_own != 0) {
        const auto it = map.find(old_own);
        if (it != map.end()) new_own = it->second;
    }
    std::vector<std::uint8_t> buf(frame.begin(), frame.end());
    if (new_own != old_own) {
        if (HandleByteLength(new_own) != own_value_bytes) {
            *why = "自句柄 " + Hex64(old_own) + "（" + std::to_string(own_value_bytes) +
                   "B）→ " + Hex64(new_own) + "（" + std::to_string(HandleByteLength(new_own)) +
                   "B）位宽不符，原地覆写不可行";
            return false;
        }
        WriteBitsBE(buf, static_cast<int>(layout.own_bit) + 8, new_own, own_value_bytes * 8);
        ++(*touched);
    }

    std::vector<RawRef> refs;
    if (!TryWalkRefs(frame, layout, &refs, why)) return false;
    for (const auto& r : refs) {
        const io::HandleReference ref{r.code, r.value};
        const std::uint64_t resolved = ref.Resolve(old_own);
        if (resolved == 0) continue;

        std::uint64_t target = resolved;
        const auto it = map.find(resolved);
        if (it != map.end()) target = it->second;
        std::uint64_t encoded = 0;
        if (!TryEncode(r.code, r.value, r.counter, new_own, target, &encoded, why)) return false;
        if (encoded == r.value) continue;
        WriteBitsBE(buf, static_cast<int>(r.at) + 8, encoded, r.counter * 8);
        ++(*touched);
    }

    FinalizeFrameCrc(&buf);
    *out = std::move(buf);
    return true;
}

bool TryRelayoutFrame(std::span<const std::uint8_t> frame, DwgVersion version,
                      const HandleRekeyMap& map, bool cross_file,
                      const std::set<std::uint64_t>* null_out,
                      std::vector<std::uint8_t>* out, int* touched, std::string* why) {
    out->assign(frame.begin(), frame.end());
    *touched = 0;
    why->clear();
    if (map.empty()) return true;
    if (!ValidateFrameAndMap(frame, map, cross_file, why)) return false;
    if (IsR2010Plus(version)) {
        *why = "整帧重排只做 pre-R2010 帧式（R2010+ 的 UMC 句柄流长度前缀未纳入重算）";
        return false;
    }
    FrameLayout layout;
    if (!TryLocate(frame, version, &layout, why)) return false;

    io::HandleReference own;
    if (!ReadOwnHandle(frame, layout, &own, why)) return false;
    const std::int64_t own_bits_old = OwnSlotBits(frame, layout);
    const std::uint64_t old_own = own.value;
    std::uint64_t new_own = old_own;
    if (old_own != 0) {
        const auto it = map.find(old_own);
        if (it != map.end()) new_own = it->second;
    }
    if (new_own == 0) {
        *why = "自句柄映射到 0（无落点）⇒ 重排后帧会失去身份";
        return false;
    }
    const int new_own_counter = HandleByteLength(new_own);
    const std::int64_t own_bits_new = 8LL * (1 + new_own_counter);

    std::vector<RawRef> refs;
    if (!TryWalkRefs(frame, layout, &refs, why)) return false;

    struct EncodedRef {
        int code = 0;
        std::uint64_t value = 0;
    };
    std::vector<EncodedRef> encoded_refs;
    encoded_refs.reserve(refs.size());
    std::int64_t hs_bits = 0;
    for (const auto& r : refs) {
        const io::HandleReference ref{r.code, r.value};
        const std::uint64_t resolved = ref.Resolve(old_own);

        const bool null_it =
            resolved != 0 && null_out != nullptr && null_out->count(resolved) != 0;
        std::uint64_t target = resolved;
        if (resolved != 0 && !null_it) {
            const auto it = map.find(resolved);
            if (it != map.end()) target = it->second;
        }
        int nc = r.code;
        std::uint64_t nv = r.value;
        if (null_it) {
            nc = 3;
            nv = 0;
        } else if (resolved != 0) {
            const auto to_relative = [&](std::uint64_t t) {
                if (t > new_own) { nc = 10; nv = t - new_own; }
                else { nc = 12; nv = new_own - t; }
            };
            switch (r.code) {
                case 0: case 2: case 3: case 4: case 5:
                    nv = target;
                    break;
                case 14:
                    if (target == new_own) break;
                    if (target == 0) {
                        *why = EncodeWhy(r.code, new_own, target);
                        return false;
                    }
                    to_relative(target);
                    break;
                case 6:
                    if (target == new_own + 1) break;
                    if (target == new_own || target == 0) {
                        *why = target == new_own
                                   ? "参照 h=" + Hex64(old_own) + " 的引用（code=" +
                                         std::to_string(r.code) + "）重排后落到自句柄 " +
                                         Hex64(new_own) +
                                         " ⇒ 自指（供体引用了靶表），整帧移植会成环"
                                   : EncodeWhy(r.code, new_own, target);
                        return false;
                    }
                    to_relative(target);
                    break;
                case 8:
                    if (new_own != 0 && target == new_own - 1) break;
                    if (target == new_own || target == 0) {
                        *why = target == new_own
                                   ? "参照 h=" + Hex64(old_own) + " 的引用（code=" +
                                         std::to_string(r.code) + "）重排后落到自句柄 " +
                                         Hex64(new_own) +
                                         " ⇒ 自指（供体引用了靶表），整帧移植会成环"
                                   : EncodeWhy(r.code, new_own, target);
                        return false;
                    }
                    to_relative(target);
                    break;
                case 10: case 12:
                    if (target == new_own) {
                        *why = "参照 h=" + Hex64(old_own) + " 的引用（code=" +
                               std::to_string(r.code) + "）重排后落到自句柄 " + Hex64(new_own) +
                               " ⇒ 自指（供体引用了靶表），整帧移植会成环";
                        return false;
                    }
                    to_relative(target);
                    break;
                default:
                    *why = "句柄槽码 " + std::to_string(r.code) + " 不在重排射程";
                    return false;
            }
        }

        const int w =
            (nc == 6 || nc == 8 || nc == 14) && !null_it ? r.counter : HandleByteLength(nv);
        hs_bits += 8LL * (1 + w);
        encoded_refs.push_back({nc, nv});
        if (nc != r.code || nv != r.value) ++(*touched);
    }

    std::size_t pos = 0;
    const std::uint32_t ms = ReadMs(frame, pos);
    if (ms == 0) {
        *why = "MS 解不出帧体长度";
        return false;
    }
    const std::int64_t after_ms_bit = static_cast<std::int64_t>(pos) * 8;

    std::uint32_t bitsize = 0;
    std::int64_t rl_bit = 0;
    {
        BitReader head(frame);
        head.SeekBits(after_ms_bit);
        (void)head.ReadBS();
        rl_bit = head.BitPosition();
        bitsize = head.ReadRL();
    }
    const std::int64_t hs_bit_new = layout.hs_bit + (own_bits_new - own_bits_old);
    const std::int64_t total_bits = (hs_bit_new - after_ms_bit) + hs_bits;
    const std::int64_t pad = (8 - total_bits % 8) % 8;
    const std::int64_t size = (total_bits + pad) / 8;
    if (size <= 0 || size >= 0x8000) {
        *why = "重排后帧体 " + std::to_string(size) + " B 超出 MS 单字射程";
        return false;
    }

    const std::int64_t bitsize_new =
        static_cast<std::int64_t>(bitsize) + (own_bits_new - own_bits_old);
    if (bitsize_new <= 0 || bitsize_new > 0xFFFFFFFFll) {
        *why = "重排后 RL bitsize " + std::to_string(bitsize_new) + " 越出 32 位射程";
        return false;
    }

    BitWriter w2;
    w2.WriteMS(static_cast<std::uint32_t>(size));
    w2.CopyBitsFrom(frame, after_ms_bit, rl_bit - after_ms_bit);
    w2.WriteRL(static_cast<std::uint32_t>(bitsize_new));
    w2.CopyBitsFrom(frame, rl_bit + 32, layout.own_bit - (rl_bit + 32));
    w2.WriteHandleRef(0, new_own);
    w2.CopyBitsFrom(frame, layout.own_bit + own_bits_old,
                    layout.hs_bit - (layout.own_bit + own_bits_old));
    for (const auto& e : encoded_refs) w2.WriteHandleRef(e.code, e.value);
    w2.AlignByte();
    std::vector<std::uint8_t> body = w2.Take();
    if (body.size() != static_cast<std::size_t>(size) + pos) {
        *why = "重排装配出 " + std::to_string(body.size()) + " B ≠ 预算 " +
               std::to_string(static_cast<std::size_t>(size) + pos) + " B（位装配自相矛盾）";
        return false;
    }
    body.resize(body.size() + 2, 0);
    FinalizeFrameCrc(&body);

    std::vector<FrameRefRecord> after;
    if (!TryListFrameRefs(body, version, &after, why)) {
        *why = "重排后帧解不闭合（" + *why + "）";
        return false;
    }
    if (after.size() != refs.size()) {
        *why = "重排前后引用枚数 " + std::to_string(refs.size()) + " → " +
               std::to_string(after.size()) + " 不同";
        return false;
    }
    for (std::size_t i = 0; i < refs.size(); ++i) {
        const io::HandleReference ref{refs[i].code, refs[i].value};
        const std::uint64_t r0 = ref.Resolve(old_own);
        const bool nulled = r0 != 0 && null_out != nullptr && null_out->count(r0) != 0;
        std::uint64_t want = r0;
        if (nulled) {
            want = 0;
        } else if (r0 != 0) {
            const auto it = map.find(r0);
            if (it != map.end()) want = it->second;
        }
        if (after[i].resolved != want) {
            *why = "重排后第 " + std::to_string(i + 1) + " 枚引用解作 " +
                   Hex64(after[i].resolved) + "、期望 " + Hex64(want);
            return false;
        }
    }

    *out = std::move(body);
    return true;
}

bool TryRewriteFrameType(std::span<const std::uint8_t> frame, DwgVersion version,
                         std::int16_t new_type, std::vector<std::uint8_t>* out,
                         std::string* why) {
    out->assign(frame.begin(), frame.end());
    why->clear();
    if (IsR2010Plus(version)) {
        *why = "帧类号改写只做 pre-R2010（R2010+ 的类型码是 BOT，且与 UMC 段耦合）";
        return false;
    }
    std::size_t pos = 0;
    const std::uint32_t ms = ReadMs(frame, pos);
    if (ms == 0) {
        *why = "MS 解不出帧体长度";
        return false;
    }
    const std::int64_t type_bit = static_cast<std::int64_t>(pos) * 8;
    std::int16_t old_type = 0;
    std::int64_t width_old = 0;
    {
        BitReader br(frame);
        br.SeekBits(type_bit);
        old_type = br.ReadBS();
        width_old = br.BitPosition() - type_bit;
    }
    if (old_type == new_type) return true;
    const int width_new = BsBitWidth(new_type);
    if (width_new != width_old) {
        *why = "类型码 " +
               Hex64(static_cast<std::uint64_t>(static_cast<std::uint16_t>(old_type))) + "（" +
               std::to_string(width_old) + " 位）→ " +
               Hex64(static_cast<std::uint64_t>(static_cast<std::uint16_t>(new_type))) + "（" +
               std::to_string(width_new) + " 位）位宽不同 ⇒ 同宽改写不成立（换宽要重排帧头，本闸不做）";
        return false;
    }

    const std::uint16_t lw = static_cast<std::uint16_t>(new_type);
    const int code = lw > 256 ? 0 : (new_type == 0 ? 2 : (new_type == 256 ? 3 : 1));
    WriteBitsBE(*out, static_cast<int>(type_bit), static_cast<std::uint64_t>(code), 2);
    if (width_new > 2) {
        const std::uint64_t payload =
            code == 1
                ? static_cast<std::uint64_t>(static_cast<std::uint8_t>(lw))
                : static_cast<std::uint64_t>(
                      static_cast<std::uint16_t>((lw >> 8) | (lw << 8)));
        WriteBitsBE(*out, static_cast<int>(type_bit) + 2, payload, width_new - 2);
    }
    FinalizeFrameCrc(out);
    return true;
}

namespace {

[[nodiscard]] int BotBitWidth(std::int16_t value) noexcept {
    const auto l = static_cast<std::uint16_t>(value);
    if (l <= 0xFF) return 10;
    if (l >= 0x1F0 && l <= 0x2EF) return 10;
    return 18;
}

void WriteBsInPlace(std::vector<std::uint8_t>& out, int type_bit, std::int16_t value,
                    int width) {
    const std::uint16_t lw = static_cast<std::uint16_t>(value);
    const int code = lw > 256 ? 0 : (value == 0 ? 2 : (value == 256 ? 3 : 1));
    WriteBitsBE(out, type_bit, static_cast<std::uint64_t>(code), 2);
    if (width <= 2) return;
    const std::uint64_t payload =
        code == 1 ? static_cast<std::uint64_t>(static_cast<std::uint8_t>(lw))
                  : static_cast<std::uint64_t>(
                        static_cast<std::uint16_t>((lw >> 8) | (lw << 8)));
    WriteBitsBE(out, type_bit + 2, payload, width - 2);
}

void WriteBotInPlace(std::vector<std::uint8_t>& out, int type_bit, std::int16_t value,
                     int width) {
    const std::uint16_t lw = static_cast<std::uint16_t>(value);
    int code = 2;
    if (lw <= 0xFF) code = 0;
    else if (lw >= 0x1F0 && lw <= 0x2EF) code = 1;
    if (width == 10) {
        WriteBitsBE(out, type_bit, static_cast<std::uint64_t>(code), 2);
        const std::uint64_t payload =
            code == 1 ? static_cast<std::uint64_t>(lw - 0x1F0)
                      : static_cast<std::uint64_t>(lw);
        WriteBitsBE(out, type_bit + 2, payload, 8);
        return;
    }
    WriteBitsBE(out, type_bit, static_cast<std::uint64_t>(code), 2);
    WriteBitsBE(out, type_bit + 2,
                static_cast<std::uint64_t>(
                    static_cast<std::uint16_t>((lw >> 8) | (lw << 8))),
                16);
}

}

bool TryReemitFrameType(std::span<const std::uint8_t> frame, DwgVersion version,
                        std::int16_t new_type, std::vector<std::uint8_t>* out,
                        std::string* why) {
    out->assign(frame.begin(), frame.end());
    why->clear();
    if (frame.size() < 4) {
        *why = "帧短于「体 + 2 字节 CRC」";
        return false;
    }
    std::size_t ms_consumed = 0;
    const std::uint32_t ms = ReadMs(frame, ms_consumed);
    if (ms == 0 || ms_consumed + ms + 2 > frame.size()) {
        *why = "MS 解不出帧体长度";
        return false;
    }
    const bool r2010 = IsR2010Plus(version);
    const std::int64_t after_ms_bit = static_cast<std::int64_t>(ms_consumed) * 8;
    std::int64_t type_bit = after_ms_bit;
    if (r2010) {

        std::size_t p = ms_consumed;
        std::int64_t hsl = 0;
        if (!TryReadUmc(frame, p, hsl)) {
            *why = "R2010+ 帧的 UMC（句柄流位数）解不开";
            return false;
        }
        type_bit = static_cast<std::int64_t>(p) * 8;
    }
    std::int16_t old_type = 0;
    std::int64_t old_width = 0;
    {
        BitReader br(frame);
        br.SeekBits(type_bit);
        old_type = r2010 ? br.ReadBOT() : br.ReadBS();
        old_width = br.BitPosition() - type_bit;
    }
    if (old_type == new_type) return true;
    const int new_width = r2010 ? BotBitWidth(new_type) : BsBitWidth(new_type);
    if (new_width == old_width) {

        if (r2010) WriteBotInPlace(*out, static_cast<int>(type_bit), new_type, new_width);
        else WriteBsInPlace(*out, static_cast<int>(type_bit), new_type, new_width);
        FinalizeFrameCrc(out);
        return true;
    }

    const std::int64_t delta = new_width - old_width;
    if (delta % 8 != 0) {
        *why = "类型码位宽差 " + std::to_string(delta) + " 位非整字节，本闸不做";
        return false;
    }
    const std::int64_t body_bits = static_cast<std::int64_t>(ms) * 8;
    const std::int64_t new_body_bits = body_bits + delta;
    if (new_body_bits <= 0 || new_body_bits / 8 >= 0x8000) {
        *why = "重排后帧体 " + std::to_string(new_body_bits / 8) + " B 超出 MS 单字射程";
        return false;
    }
    const std::int64_t new_body_bytes = new_body_bits / 8;
    std::int64_t copy_from = type_bit + old_width;
    std::int64_t new_bitsize = 0;
    if (!r2010) {

        BitReader br(frame);
        br.SeekBits(copy_from);
        const std::int64_t bitsize = static_cast<std::int64_t>(br.ReadRL());
        new_bitsize = bitsize + delta;
        if (new_bitsize <= 0 || new_bitsize > 0xFFFFFFFFll) {
            *why = "重排后 RL bitsize " + std::to_string(new_bitsize) + " 越出 32 位射程";
            return false;
        }
        copy_from += 32;
    }
    const std::int64_t body_end_bit = static_cast<std::int64_t>(frame.size() - 2) * 8;
    if (copy_from > body_end_bit) {
        *why = "类型码之后无帧体可搬（帧形不合）";
        return false;
    }
    BitWriter w;
    w.WriteMS(static_cast<std::uint32_t>(new_body_bytes));
    if (r2010) w.CopyBitsFrom(frame, after_ms_bit, type_bit - after_ms_bit);
    if (r2010) w.WriteBOT(new_type);
    else w.WriteBS(new_type);
    if (!r2010) w.WriteRL(static_cast<std::uint32_t>(new_bitsize));
    w.CopyBitsFrom(frame, copy_from, body_end_bit - copy_from);
    w.AlignByte();
    std::vector<std::uint8_t> buf = w.Take();
    const std::size_t expect_prefix = static_cast<std::size_t>(type_bit / 8);
    if (buf.size() != expect_prefix + static_cast<std::size_t>(new_body_bytes)) {
        *why = "重排装配出 " + std::to_string(buf.size()) + " B ≠ 预算 " +
               std::to_string(expect_prefix + static_cast<std::size_t>(new_body_bytes)) +
               " B（位装配自相矛盾）";
        return false;
    }
    buf.resize(buf.size() + 2, 0);
    FinalizeFrameCrc(&buf);
    *out = std::move(buf);
    return true;
}

bool TryListFrameRefs(std::span<const std::uint8_t> frame, DwgVersion version,
                      std::vector<FrameRefRecord>* refs, std::string* why) {    refs->clear();
    FrameLayout layout;
    if (!TryLocate(frame, version, &layout, why)) return false;
    io::HandleReference own;
    if (!ReadOwnHandle(frame, layout, &own, why)) return false;
    std::vector<RawRef> raw;
    if (!TryWalkRefs(frame, layout, &raw, why)) return false;
    for (const auto& r : raw) {
        const io::HandleReference ref{r.code, r.value};
        refs->push_back({r.code, r.value, ref.Resolve(own.value)});
    }
    return true;
}

bool TryReadFrameOwnHandle(std::span<const std::uint8_t> frame, DwgVersion version,
                           std::uint64_t* own, std::string* why) {
    FrameLayout layout;
    if (!TryLocate(frame, version, &layout, why)) return false;
    io::HandleReference h;
    if (!ReadOwnHandle(frame, layout, &h, why)) return false;
    *own = h.value;
    return true;
}

void FinalizeFrameCrc(std::vector<std::uint8_t>* frame) {
    if (frame->size() < 2) return;
    const std::size_t body_len = frame->size() - 2;
    const std::uint16_t crc = ComputeCrc16Dwg(
        std::span<const std::uint8_t>(frame->data(), body_len));
    (*frame)[body_len] = static_cast<std::uint8_t>(crc & 0xFF);
    (*frame)[body_len + 1] = static_cast<std::uint8_t>(crc >> 8);
}

}
