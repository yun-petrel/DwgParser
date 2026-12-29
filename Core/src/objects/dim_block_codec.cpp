#include "dwg/core/objects/edit_ops.hpp"

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/object_frame_rekey.hpp"
#include "dwg/core/version.hpp"
#include "reader/entity_reader_families.hpp"
#include "reader/entity_type_codes.hpp"

namespace dwg::core::objects {
namespace {

using entity_type_codes_internal::kTypeBlock;
using entity_type_codes_internal::kTypeEndBlk;
using entity_type_codes_internal::kTypeLine;
using entity_type_codes_internal::kTypeMText;
using entity_type_codes_internal::kTypeSolid;

constexpr std::int16_t kTypeBlockHeader = 0x31;

constexpr std::uint16_t kEedCodepage = 39;

void WriteInlineTv(io::BitWriter& w, const std::string& value) {
    w.WriteBS(static_cast<std::int16_t>(value.size()));
    for (const char c : value) w.WriteRC(static_cast<std::uint8_t>(c));
}

void WriteCommonEntityData(io::BitWriter& w, std::uint8_t entmode, std::uint16_t color) {
    w.WriteB(false);
    w.WriteBB(entmode);
    w.WriteBL(0);
    w.WriteB(true);
    w.WriteBS(static_cast<std::int16_t>(color));
    w.WriteBD(1.0);
    w.WriteBB(0);
    w.WriteBB(0);
    w.WriteBS(0);
    w.WriteRC(0);
}

std::vector<std::uint8_t> FinalizeFrame(std::int16_t type_code, io::BitWriter& body,
                                        io::BitWriter& handles) {
    const std::int64_t body_bits = body.BitPosition();
    const std::int64_t handle_bits = handles.BitPosition();
    const auto body_bytes = body.Take();
    const auto handle_bytes = handles.Take();
    io::BitWriter type_w;
    type_w.WriteBS(type_code);
    const std::int64_t type_bits = type_w.BitPosition();
    const auto type_bytes = type_w.Take();

    io::BitWriter main;
    main.AlignByte();
    const std::size_t ms_start = main.BytePosition();
    const std::int64_t total_bits = type_bits + 32 + body_bits + handle_bits;
    main.WriteMS(static_cast<std::uint32_t>((total_bits + 7) / 8));
    main.CopyBitsFrom(type_bytes, 0, type_bits);
    main.WriteRL(static_cast<std::uint32_t>(type_bits + 32 + body_bits));
    main.CopyBitsFrom(body_bytes, 0, body_bits);
    main.CopyBitsFrom(handle_bytes, 0, handle_bits);
    main.AlignByte();
    main.WriteCrc16DwgFrom(ms_start);
    return main.Take();
}

bool TryReadMsField(std::span<const std::uint8_t> data, std::size_t offset,
                    std::size_t& consumed, std::uint32_t& value) {
    if (offset + 2 > data.size()) return false;
    const std::uint16_t lo = static_cast<std::uint16_t>(data[offset]) |
                              (static_cast<std::uint16_t>(data[offset + 1]) << 8);
    if ((lo & 0x8000) == 0) {
        consumed = 2;
        value = lo;
        return value != 0;
    }
    if (offset + 4 > data.size()) return false;
    const std::uint16_t hi = static_cast<std::uint16_t>(data[offset + 2]) |
                             (static_cast<std::uint16_t>(data[offset + 3]) << 8);
    consumed = 4;
    value = (static_cast<std::uint32_t>(lo & 0x7FFF)) |
            (static_cast<std::uint32_t>(hi) << 15);
    return value != 0;
}

int BlBitLength(std::int64_t value) {
    if (value == 0 || value == 256) return 2;
    if (value > 0 && value <= 255) return 10;
    return 34;
}

}

std::vector<std::uint8_t> BuildDstyleEedPayload(
    const std::vector<std::pair<std::int16_t, double>>& overrides) {
    std::vector<std::uint8_t> p;
    const auto rc = [&](std::uint8_t b) { p.push_back(b); };
    const auto rs = [&](std::uint16_t v) {
        p.push_back(static_cast<std::uint8_t>(v & 0xFF));
        p.push_back(static_cast<std::uint8_t>(v >> 8));
    };
    const auto rd = [&](double d) {
        std::uint64_t bits = 0;
        std::memcpy(&bits, &d, sizeof(bits));
        for (int i = 0; i < 8; ++i) {
            p.push_back(static_cast<std::uint8_t>((bits >> (8 * i)) & 0xFF));
        }
    };

    static const char kName[] = "DSTYLE";
    rc(0);
    rc(static_cast<std::uint8_t>(sizeof(kName)));
    rc(static_cast<std::uint8_t>(kEedCodepage >> 8));
    rc(static_cast<std::uint8_t>(kEedCodepage & 0xFF));
    for (const char* q = kName; *q != '\0'; ++q) rc(static_cast<std::uint8_t>(*q));
    rc(0);
    rc(2);
    rc(0);
    for (const auto& [code, value] : overrides) {
        rc(70);
        rs(static_cast<std::uint16_t>(code));

        const bool real_code = (code >= 40 && code <= 48) || (code >= 140 && code <= 147);
        if (real_code || value != std::floor(value) || value < -32768.0 || value > 32767.0) {
            rc(40);
            rd(value);
        } else {
            rc(70);
            rs(static_cast<std::uint16_t>(static_cast<std::int16_t>(value)));
        }
    }
    rc(2);
    rc(1);
    return p;
}

namespace {

struct DecodedDstyle {
    std::vector<std::pair<std::int16_t, double>> values;
    std::vector<std::pair<std::int16_t, std::uint64_t>> handles;
};

DecodedDstyle DecodeDstyle(const std::vector<std::uint8_t>& p) {
    DecodedDstyle out;
    std::size_t i = 0;
    while (i + 1 < p.size() && p[i] != 2) ++i;
    if (i + 1 >= p.size() || p[i + 1] != 0) return out;
    i += 2;
    while (i < p.size()) {
        const std::uint8_t tag = p[i++];
        if (tag == 2) break;
        if (tag != 70 || i + 2 > p.size()) return out;
        const auto code = static_cast<std::int16_t>(
            static_cast<std::uint16_t>(p[i]) | (static_cast<std::uint16_t>(p[i + 1]) << 8));
        i += 2;
        if (i >= p.size()) return out;
        const std::uint8_t vtag = p[i++];
        if (vtag == 40) {
            if (i + 8 > p.size()) return out;
            std::uint64_t bits = 0;
            for (int b = 0; b < 8; ++b)
                bits |= static_cast<std::uint64_t>(p[i + b]) << (8 * b);
            double d = 0.0;
            std::memcpy(&d, &bits, sizeof d);
            i += 8;
            out.values.emplace_back(code, d);
        } else if (vtag == 70) {
            if (i + 2 > p.size()) return out;
            const auto v = static_cast<std::int16_t>(
                static_cast<std::uint16_t>(p[i]) | (static_cast<std::uint16_t>(p[i + 1]) << 8));
            i += 2;
            out.values.emplace_back(code, v);
        } else if (vtag == 5) {
            if (i + 8 > p.size()) return out;
            std::uint64_t h = 0;
            for (int b = 0; b < 8; ++b) h = (h << 8) | p[i + b];
            i += 8;
            out.handles.emplace_back(code, h);
        } else {
            return out;
        }
    }
    return out;
}

}

std::vector<std::pair<std::int16_t, double>> DecodeDstyleEedPayload(
    const std::vector<std::uint8_t>& p) {
    return DecodeDstyle(p).values;
}

std::vector<std::pair<std::int16_t, std::uint64_t>> DecodeDstyleEedHandleOverrides(
    const std::vector<std::uint8_t>& p) {
    return DecodeDstyle(p).handles;
}

std::optional<std::vector<std::vector<std::uint8_t>>> BuildDimBlockFrames(
    DwgVersion version, std::uint64_t btr_handle, std::uint64_t begin_handle,
    std::uint64_t end_handle, std::uint64_t first_content_handle,
    const std::vector<DimBlockItem>& items, const FrameContext& ctx,
    std::uint64_t control_handle, std::string* why) {
    const auto fail = [why](std::string message) {
        if (why != nullptr) *why = std::move(message);
        return std::nullopt;
    };
    if (items.empty()) return fail("块内容为空");
    if (version != DwgVersion::kAc1018) {
        return fail("匿名 *D 块只接 AC1018 同档目标（C# §1059 同射程）");
    }
    if (control_handle == 0) return fail("图内无 BLOCK_CONTROL（0x30），块头会悬空");

    std::vector<std::vector<std::uint8_t>> frames;

    {
        io::BitWriter body;
        body.WriteHandleRef(0, btr_handle);
        body.WriteBS(0);
        body.WriteBL(0);
        body.WriteB(true);
        WriteInlineTv(body, "*D");
        body.WriteB(true);
        body.WriteBS(0);
        body.WriteB(false);
        body.WriteB(true);
        body.WriteB(false);
        body.WriteB(false);
        body.WriteB(false);
        body.WriteB(false);
        body.WriteBL(static_cast<std::uint32_t>(items.size()));
        body.WriteBD(0.0);
        body.WriteBD(0.0);
        body.WriteBD(0.0);
        WriteInlineTv(body, "");
        body.WriteRC(0);
        WriteInlineTv(body, "");
        body.WriteBL(0);
        io::BitWriter handles;
        handles.WriteHandleRef(4, control_handle);
        handles.WriteHandleRef(5, 0);
        handles.WriteHandleRef(3, begin_handle);
        for (std::size_t i = 0; i < items.size(); ++i) {
            handles.WriteHandleRef(3, first_content_handle + i);
        }
        handles.WriteHandleRef(3, end_handle);
        handles.WriteHandleRef(5, 0);
        frames.push_back(FinalizeFrame(kTypeBlockHeader, body, handles));
    }

    for (const bool is_begin : {true, false}) {
        io::BitWriter body;
        body.WriteHandleRef(0, is_begin ? begin_handle : end_handle);
        body.WriteBS(0);
        WriteCommonEntityData(body, 0, 256);
        if (is_begin) WriteInlineTv(body, "*D");
        io::BitWriter handles;
        handles.WriteHandleRef(4, btr_handle);
        handles.WriteHandleRef(5, ctx.layer_handle);
        frames.push_back(FinalizeFrame(is_begin ? kTypeBlock : kTypeEndBlk, body, handles));
    }

    for (std::size_t i = 0; i < items.size(); ++i) {
        const auto& item = items[i];
        EditOp e;
        FrameContext c = ctx;
        c.entmode = 0;
        c.owner_handle = btr_handle;
        c.dimstyle_handle = 0;
        c.dimblock_handle = 0;
        std::int16_t type_code = 0;
        switch (item.type) {
            case DimBlockItem::Type::kLine:
                e.kind = EditOp::Kind::kAddLine;
                e.x1 = item.x1;
                e.y1 = item.y1;
                e.x2 = item.x2;
                e.y2 = item.y2;
                type_code = kTypeLine;
                break;
            case DimBlockItem::Type::kSolid:
                e.kind = EditOp::Kind::kAddSolid;
                e.x1 = item.x1;
                e.y1 = item.y1;
                e.x2 = item.x2;
                e.y2 = item.y2;
                e.x3 = item.x3;
                e.y3 = item.y3;
                e.x4 = item.x3;
                e.y4 = item.y3;
                type_code = kTypeSolid;
                break;
            case DimBlockItem::Type::kText:
                e.kind = EditOp::Kind::kAddMText;
                e.text = item.text;
                e.height = item.height;
                e.rotation = item.rotation;
                e.attachment = 5;
                e.x1 = item.x1;
                e.y1 = item.y1;
                type_code = kTypeMText;
                break;
        }
        std::string frame_why;
        auto frame = BuildEntityFrame(version, first_content_handle + i, type_code, e, c,
                                      &frame_why);
        if (!frame) return fail("块内容帧发射失败（" + frame_why + "）");
        frames.push_back(std::move(*frame));
    }
    return frames;
}

std::optional<std::vector<std::uint8_t>> PatchBlockControlAddEntry(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    std::uint64_t new_entry, std::string* why) {
    return PatchBlockControlAddEntries(data, ms_start, version, {new_entry}, why);
}

std::optional<std::vector<std::uint8_t>> PatchBlockControlAddEntries(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    const std::vector<std::uint64_t>& new_entries, std::string* why) {
    const auto fail = [why](std::string message) {
        if (why != nullptr) *why = std::move(message);
        return std::nullopt;
    };
    if (new_entries.empty()) return fail("条目批为空（无可登记条目）");
    if (version != DwgVersion::kAc1018) {
        return fail("BLOCK_CONTROL 条目扩容只接 AC1018 同档（跨版本公共头布局另票）");
    }
    std::size_t ms_consumed = 0;
    std::uint32_t ms_size = 0;
    if (!TryReadMsField(data, ms_start, ms_consumed, ms_size) || ms_size == 0) {
        return fail("BLOCK_CONTROL 帧 MS 字段不可读");
    }
    const std::uint64_t frame_end =
        static_cast<std::uint64_t>(ms_start) + ms_consumed + ms_size + 2;
    if (frame_end > data.size()) return fail("帧界越出对象流");
    const std::int64_t crc_bit = static_cast<std::int64_t>(frame_end - 2) * 8;

    std::int64_t num_reactors = 0;
    bool xdic_missing = false;
    std::int64_t num_entries = 0;
    std::int64_t ne_bit = 0;
    std::int64_t ne_end_bit = 0;
    std::int64_t hs = 0;
    try {
        io::BitReader br(data);
        const std::int64_t type_start_bit =
            static_cast<std::int64_t>(ms_start + ms_consumed) * 8;
        br.SeekBits(type_start_bit);
        (void)br.ReadBS();

        const std::uint32_t bitsize = static_cast<std::uint32_t>(br.ReadRL());
        hs = type_start_bit + static_cast<std::int64_t>(bitsize);
        (void)br.ReadHandle();
        if (!families::SkipEed(br)) return fail("EED 链解不动");
        num_reactors = br.ReadBL();
        if (num_reactors < 0 || num_reactors > 100'000) return fail("reactors 计数越界");
        xdic_missing = br.ReadB();
        ne_bit = br.BitPosition();
        num_entries = br.ReadBL();
        if (num_entries < 1 || num_entries > 65'536) {
            return fail("num_entries 越界（空表/超界不可插）");
        }
        ne_end_bit = br.BitPosition();
        if (hs < ne_end_bit || hs > crc_bit) return fail("句柄流起点锚不合（bitsize 越界）");
    } catch (const io::BitStreamError& e) {
        return fail(std::string("数据区走查越界（") + e.what() + "）");
    }
    const int ne_bits = static_cast<int>(ne_end_bit - ne_bit);

    std::int64_t ee = 0;
    int last_code = -1;
    try {
        io::BitReader hb(data);
        hb.SeekBits(hs);
        (void)hb.ReadHandle();
        for (std::int64_t i = 0; i < num_reactors; ++i) (void)hb.ReadHandle();
        if (!xdic_missing) (void)hb.ReadHandle();
        for (std::int64_t i = 0; i < num_entries; ++i) {
            const io::HandleReference ref = hb.ReadHandle();
            last_code = ref.code;
        }
        ee = hb.BitPosition();
    } catch (const io::BitStreamError& e) {
        return fail(std::string("句柄流走查越界（") + e.what() + "）");
    }
    if (ee + 16 > crc_bit) return fail("条目向量越出 CRC 边界（帧残缺）");

    const std::int64_t add_count = static_cast<std::int64_t>(new_entries.size());
    if (BlBitLength(num_entries + add_count) != ne_bits) {
        return fail("num_entries 变宽（" + std::to_string(ne_bits) + " 位形装不下 " +
                    std::to_string(num_entries + add_count) + "）；本刀不挪数据区");
    }
    if (last_code != 0 && last_code != 2 && last_code != 3 && last_code != 4 &&
        last_code != 5) {
        return fail("末枚条目引用码非绝对形（code=" + std::to_string(last_code) +
                    "；相对码换算另票）");
    }

    io::BitWriter w;
    w.CopyBitsFrom(data, static_cast<std::int64_t>(ms_start) * 8,
                   ne_bit - static_cast<std::int64_t>(ms_start) * 8);
    w.WriteBL(static_cast<std::uint32_t>(num_entries + add_count));
    w.CopyBitsFrom(data, ne_end_bit, hs - ne_end_bit);
    w.CopyBitsFrom(data, hs, ee - hs);
    for (const auto entry : new_entries) w.WriteHandleRef(last_code, entry);
    w.CopyBitsFrom(data, ee, crc_bit - ee);
    w.WriteCrc16DwgFrom(0);
    auto bytes = w.Take();

    const std::size_t old_frame_bytes = frame_end - ms_start;
    if (bytes.size() <= old_frame_bytes) return fail("重拼帧长未增长（内部错误）");
    const std::uint64_t new_ms_value =
        static_cast<std::uint64_t>(ms_size) + (bytes.size() - old_frame_bytes);
    const bool ms_same_width = (ms_consumed == 2 && new_ms_value < 0x8000ull) ||
                               (ms_consumed == 4 && new_ms_value < 0x40000000ull);
    if (!ms_same_width) return fail("帧长增长越出 MS 位宽");
    if (ms_consumed == 2) {
        bytes[0] = static_cast<std::uint8_t>(new_ms_value & 0xFF);
        bytes[1] = static_cast<std::uint8_t>((new_ms_value >> 8) & 0xFF);
    } else {
        const std::uint16_t lo =
            static_cast<std::uint16_t>((new_ms_value & 0x7FFF) | 0x8000);
        const std::uint16_t hi = static_cast<std::uint16_t>(new_ms_value >> 15);
        bytes[0] = static_cast<std::uint8_t>(lo & 0xFF);
        bytes[1] = static_cast<std::uint8_t>(lo >> 8);
        bytes[2] = static_cast<std::uint8_t>(hi & 0xFF);
        bytes[3] = static_cast<std::uint8_t>(hi >> 8);
    }

    FinalizeFrameCrc(&bytes);
    return bytes;
}

}
