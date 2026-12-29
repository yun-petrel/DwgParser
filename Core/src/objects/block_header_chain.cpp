#include "dwg/core/objects/edit_ops.hpp"

#include <optional>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/entity_common_section.hpp"
#include "dwg/core/objects/object_frame_rekey.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {
namespace {

constexpr std::int16_t kBlockHeaderCode = 0x31;

bool LocateHandleStream(const std::vector<std::uint8_t>& objects,
                        const ObjectFrame& frame, DwgVersion version,
                        std::int64_t* hs_out, std::int64_t* end_out,
                        std::string* why) {
    if (IsR2010Plus(version)) {
        if (why != nullptr) *why = "链形腿只服务 pre-R2010（AC1015）帧";
        return false;
    }
    io::BitReader rl(objects);
    rl.SeekBits(frame.TypeEndBit());
    const std::uint32_t bitsize = rl.ReadRL();
    if (bitsize == 0) {
        if (why != nullptr) *why = "RL bitsize 为 0（帧锚不合）";
        return false;
    }
    const std::int64_t hs = static_cast<std::int64_t>(frame.BodyStart()) * 8 +
                            static_cast<std::int64_t>(bitsize);
    const std::int64_t end = static_cast<std::int64_t>(frame.BodyEnd()) * 8;
    if (hs <= 0 || end <= hs ||
        end > static_cast<std::int64_t>(objects.size()) * 8) {
        if (why != nullptr) *why = "句柄流锚越界（帧锚不合）";
        return false;
    }
    *hs_out = hs;
    *end_out = end;
    return true;
}

struct RawRef {
    std::int64_t bit = 0;
    int bits = 0;
    int code = 0;
    int n = 0;
    std::uint64_t value = 0;
};

RawRef ReadRefAt(io::BitReader& br, const std::vector<std::uint8_t>& objects,
                 std::int64_t bit) {
    br.SeekBits(bit);
    RawRef r;
    r.bit = bit;
    const int cc = br.ReadRC();
    r.n = cc & 0xF;
    r.code = cc >> 4;
    r.bits = 8 + r.n * 8;
    for (int i = 0; i < r.n; ++i) {
        r.value = (r.value << 8) | static_cast<std::uint64_t>(br.ReadRC());
    }
    (void)objects;
    return r;
}

bool EncodeRefPayload(const RawRef& orig, std::uint64_t own, std::uint64_t target,
                      int* code_out, std::vector<std::uint8_t>* payload_out,
                      std::string* why) {
    const auto fail = [why](std::string reason) {
        if (why != nullptr) *why = std::move(reason);
        return false;
    };
    const auto put = [&](int code, std::uint64_t v) {
        *code_out = code;
        payload_out->assign(orig.n, 0);
        for (int i = 0; i < orig.n; ++i) {
            (*payload_out)[orig.n - 1 - i] = static_cast<std::uint8_t>((v >> (8 * i)) & 0xFF);
        }
        const std::uint64_t limit = orig.n >= 8 ? ~0ULL : (1ULL << (8 * orig.n));
        if (orig.n < 8 && v >= limit) {
            return fail("链槽改写：新值 0x" + std::to_string(v) + " 超出原引用 " +
                        std::to_string(orig.n) + " 字节负载（同宽门），宁不改");
        }
        return true;
    };
    if (target == 0) return put(4, 0);
    switch (orig.code) {
        case 3:
        case 4:
            return put(orig.code, target);
        case 10:
            if (target < own) {
                return fail("链槽改写：相对引用 code 10 无法表达更小句柄，宁不改");
            }
            return put(10, target - own);
        case 12:
            if (target > own) {
                return fail("链槽改写：相对引用 code 12 无法表达更大句柄，宁不改");
            }
            return put(12, own - target);
        case 6:
        case 8:
        case 14:

            return fail("链槽改写：1 字节相对引用（code " + std::to_string(orig.code) +
                        "）无法表达新目标，宁不改");
        default:
            return fail("链槽改写：未知引用码 " + std::to_string(orig.code) + "，宁不改");
    }
}

std::optional<EntityChainLinks> ReadLinksFrom(std::span<const std::uint8_t> data,
                                              std::size_t ms_start, std::uint64_t own,
                                              std::uint64_t body_end_exclusive,
                                              DwgVersion version, std::string* why) {
    const auto fail = [why](std::string reason) {
        if (why != nullptr) *why = std::move(reason);
        return std::nullopt;
    };
    if (version != DwgVersion::kAc1015) {
        return fail(std::string("链槽读取失败：链形腿只服务 AC1015（R2000）实体帧。"));
    }
    EntityCommonSection sec;
    std::string parse_why;
    if (!TryParseEntityCommonSection(data, ms_start, version, &sec, &parse_why)) {
        return fail("链槽读取失败：实体帧公共段解不开（" + parse_why + "）");
    }
    const std::int64_t hs = EntityHandleStreamStartBit(data, ms_start, sec, version);
    const std::int64_t end = static_cast<std::int64_t>(body_end_exclusive) * 8;
    if (hs < 0 || end <= hs) {
        return fail(std::string("链槽读取失败：句柄流锚越界。"));
    }
    EntityChainLinks out;
    try {
        io::BitReader br(data);
        br.SeekBits(hs);
        out.ent_mode = sec.common.ent_mode;
        if (sec.common.ent_mode == 0) {
            const io::HandleReference owner = br.ReadHandle();
            out.owner_entity = owner.Resolve(own);
        }
        const std::uint32_t reactors =
            sec.common.num_reactors < 10000u ? sec.common.num_reactors : 10000u;
        for (std::uint32_t i = 0; i < reactors; ++i) (void)br.ReadHandle();
        if (!IsR2004Plus(version) || !sec.common.is_xdic_missing) (void)br.ReadHandle();
        if (IsR2004Plus(version) || sec.common.no_links) {
            out.has_links = false;
            return out;
        }
        out.has_links = true;
        const std::int64_t prev_bit = br.BitPosition();
        const io::HandleReference prev = br.ReadHandle();
        const std::int64_t next_bit = br.BitPosition();
        const io::HandleReference next = br.ReadHandle();
        out.prev_bit = prev_bit;
        out.prev_bits = static_cast<int>(next_bit - prev_bit);
        out.prev_entity = prev.Resolve(own);
        out.next_bit = next_bit;
        out.next_bits = static_cast<int>(br.BitPosition() - next_bit);
        out.next_entity = next.Resolve(own);
    } catch (const io::BitStreamError& ex) {

        return fail(std::string("链槽读取失败：位流越界/坏形（") + ex.what() + "）");
    }
    return out;
}

}

std::optional<BlockChainHead> TryReadBlockChainHead(
    const std::vector<std::uint8_t>& objects, const ObjectFrame& header_frame,
    DwgVersion version, std::string* why) {
    const auto fail = [why](std::string reason) {
        if (why != nullptr) *why = std::move(reason);
        return std::nullopt;
    };
    if (version != DwgVersion::kAc1015) {
        return fail(std::string("链头读取失败：链形腿只服务 AC1015（R2000）块头；"
                                "R2004+ 走 owned 向量（ReadOwnedVector / Patch 层）。"));
    }
    if (header_frame.TypeCode() != kBlockHeaderCode) {
        return fail(std::string("链头读取失败：落点帧不是 BLOCK_HEADER(0x31)。"));
    }
    std::int64_t hs = 0;
    std::int64_t end = 0;
    if (!LocateHandleStream(objects, header_frame, version, &hs, &end, why)) {
        return fail(why != nullptr && !why->empty() ? *why : "帧锚不合");
    }

    io::BitReader br(objects);
    int prev_code = -1;
    std::int64_t p = hs;
    bool found_begin = false;
    RawRef first;
    RawRef last;
    try {
        while (p + 8 <= end) {
            const RawRef r = ReadRefAt(br, objects, p);
            if (p + r.bits > end) break;
            if (r.code == 0 && r.n == 0) break;
            if (found_begin) {

                if (r.value == 0 || (r.code != 3 && r.code != 4)) {
                    return fail(std::string("链头读取失败：BLOCK_BEGIN 后引用形不合"
                                            "（期望非空 (3|4,·) first/last），宁不改。"));
                }
                if (first.bits == 0) {
                    first = r;
                } else {
                    last = r;
                    break;
                }
            } else if (r.code == 3 && prev_code == 5) {
                found_begin = true;
            }
            prev_code = r.code;
            p += r.bits;
        }
    } catch (const io::BitStreamError& ex) {
        return fail(std::string("链头读取失败：位流越界/坏形（") + ex.what() + "）");
    }
    if (!found_begin || first.bits == 0 || last.bits == 0) {
        return fail(std::string("链头读取失败：块头句柄流谱不合"
                                "（(5,·)→(3,·)BLOCK_BEGIN→first→last 谱不闭合），宁不改。"));
    }
    BlockChainHead head;
    head.first_entity = first.value;
    head.last_entity = last.value;
    head.first_bit = first.bit;
    head.first_bits = first.bits;
    head.last_bit = last.bit;
    head.last_bits = last.bits;
    return head;
}

std::optional<EntityChainLinks> TryReadEntityChainLinks(
    const std::vector<std::uint8_t>& objects, const ObjectFrame& frame,
    DwgVersion version, std::string* why) {
    return ReadLinksFrom(objects, frame.MsStart(), frame.Handle(),
                         static_cast<std::uint64_t>(frame.BodyEnd()), version, why);
}

std::optional<EntityChainLinks> TryReadEntityChainLinks(
    std::span<const std::uint8_t> objects, const ObjectFrame& frame,
    DwgVersion version, std::string* why) {
    return ReadLinksFrom(objects, frame.MsStart(), frame.Handle(),
                         static_cast<std::uint64_t>(frame.BodyEnd()), version, why);
}

std::optional<std::vector<std::uint8_t>> PatchBlockChainHead(
    const std::vector<std::uint8_t>& objects, const ObjectFrame& header_frame,
    DwgVersion version, std::uint64_t new_first, std::uint64_t new_last,
    std::string* why) {
    const auto fail = [why](std::string reason) {
        if (why != nullptr) *why = std::move(reason);
        return std::nullopt;
    };
    auto head = TryReadBlockChainHead(objects, header_frame, version, why);
    if (!head.has_value()) {
        return fail(why != nullptr && !why->empty() ? *why : "链头读取失败");
    }

    const std::size_t ms = header_frame.MsStart();
    const std::size_t frame_end = static_cast<std::size_t>(header_frame.BodyEnd()) + 2;
    std::vector<std::uint8_t> buf(objects.begin() + static_cast<std::ptrdiff_t>(ms),
                                  objects.begin() + static_cast<std::ptrdiff_t>(frame_end));
    const std::int64_t base_bit = static_cast<std::int64_t>(ms) * 8;
    const std::int64_t total_bits = static_cast<std::int64_t>(buf.size()) * 8 - 16;

    struct Slot {
        std::int64_t bit;
        int bits;
        std::uint64_t target;
    };
    const Slot slots[2] = {{head->first_bit, head->first_bits, new_first},
                           {head->last_bit, head->last_bits, new_last}};
    io::BitReader rd(buf);
    io::BitWriter w;
    std::int64_t cursor = 0;
    for (const auto& slot : slots) {
        const RawRef orig = ReadRefAt(rd, buf, slot.bit - base_bit);
        int code = orig.code;
        std::vector<std::uint8_t> payload;
        const std::uint64_t own = header_frame.Handle();
        if (!EncodeRefPayload(orig, own, slot.target, &code, &payload, why)) {
            return fail(why != nullptr && !why->empty() ? *why : "链头改写失败");
        }
        const std::int64_t rel = slot.bit - base_bit;
        if (rel < cursor) {
            return fail(std::string("链头改写失败：引用锚位交叠。"));
        }
        w.CopyBitsFrom(buf, cursor, rel - cursor);
        w.WriteRC(static_cast<std::uint8_t>((code << 4) | orig.n));
        for (const std::uint8_t b : payload) w.WriteRC(b);
        cursor = rel + orig.bits;
    }
    w.CopyBitsFrom(buf, cursor, total_bits - cursor);
    auto out = w.Take();
    out.resize(buf.size(), 0);
    FinalizeFrameCrc(&out);
    return out;
}

std::optional<std::vector<std::uint8_t>> PatchEntityChainLinks(
    const std::vector<std::uint8_t>& frame_bytes, std::uint64_t own_handle,
    DwgVersion version, const std::optional<std::uint64_t>& new_prev,
    const std::optional<std::uint64_t>& new_next, std::string* why) {
    const auto fail = [why](std::string reason) {
        if (why != nullptr) *why = std::move(reason);
        return std::nullopt;
    };
    if (frame_bytes.size() < 3) return fail(std::string("链槽改写失败：帧切片过短。"));

    auto links = ReadLinksFrom(frame_bytes, 0, own_handle,
                               static_cast<std::uint64_t>(frame_bytes.size() - 2),
                               version, why);
    if (!links.has_value()) {
        return fail(why != nullptr && !why->empty() ? *why : "链槽读取失败");
    }
    const auto unchanged = [&]() {
        return std::optional<std::vector<std::uint8_t>>(frame_bytes);
    };
    if (!links->has_links) {

        return unchanged();
    }
    const bool change_prev = new_prev.has_value() && *new_prev != links->prev_entity;
    const bool change_next = new_next.has_value() && *new_next != links->next_entity;
    if (!change_prev && !change_next) return unchanged();

    const std::int64_t total_bits = static_cast<std::int64_t>(frame_bytes.size()) * 8 - 16;
    io::BitReader rd(frame_bytes);
    io::BitWriter w;
    std::int64_t cursor = 0;

    const auto rewrite = [&](std::int64_t anchor_bit, std::uint64_t target) -> bool {
        const RawRef orig = ReadRefAt(rd, frame_bytes, anchor_bit);
        int code = orig.code;
        std::vector<std::uint8_t> payload;
        if (!EncodeRefPayload(orig, own_handle, target, &code, &payload, why)) {
            return false;
        }
        w.CopyBitsFrom(frame_bytes, cursor, anchor_bit - cursor);
        w.WriteRC(static_cast<std::uint8_t>((code << 4) | orig.n));
        for (const std::uint8_t b : payload) w.WriteRC(b);
        cursor = anchor_bit + orig.bits;
        return true;
    };
    if (change_prev && !rewrite(links->prev_bit, *new_prev)) {
        return fail(why != nullptr && !why->empty() ? *why : "链槽改写失败");
    }
    if (change_next && !rewrite(links->next_bit, *new_next)) {
        return fail(why != nullptr && !why->empty() ? *why : "链槽改写失败");
    }
    w.CopyBitsFrom(frame_bytes, cursor, total_bits - cursor);
    auto out = w.Take();
    out.resize(frame_bytes.size(), 0);
    FinalizeFrameCrc(&out);
    return out;
}

}
