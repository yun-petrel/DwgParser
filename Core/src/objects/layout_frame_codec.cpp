#include "dwg/core/objects/layout_frame_codec.hpp"

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/version.hpp"
#include "reader/entity_type_codes.hpp"
#include "tv_codepage.hpp"

namespace dwg::core::objects {
namespace {

using io::BitReader;
using io::BitWriter;

constexpr std::int16_t kBlockControlCode = 0x30;
constexpr std::int16_t kBlockHeaderCode = 0x31;

std::size_t DecodeUtf8Cp(const std::string& s, std::size_t i, std::uint32_t* cp) {
    const auto b0 = static_cast<std::uint8_t>(s[i]);
    if (b0 < 0x80) { *cp = b0; return 1; }
    const std::size_t n = s.size();
    if ((b0 & 0xE0) == 0xC0 && i + 1 < n) {
        *cp = (static_cast<std::uint32_t>(b0 & 0x1F) << 6) |
              (static_cast<std::uint8_t>(s[i + 1]) & 0x3F);
        return 2;
    }
    if ((b0 & 0xF0) == 0xE0 && i + 2 < n) {
        *cp = (static_cast<std::uint32_t>(b0 & 0x0F) << 12) |
              (static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[i + 1]) & 0x3F) << 6) |
              (static_cast<std::uint8_t>(s[i + 2]) & 0x3F);
        return 3;
    }
    if ((b0 & 0xF8) == 0xF0 && i + 3 < n) {
        *cp = (static_cast<std::uint32_t>(b0 & 0x07) << 18) |
              (static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[i + 1]) & 0x3F) << 12) |
              (static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[i + 2]) & 0x3F) << 6) |
              (static_cast<std::uint8_t>(s[i + 3]) & 0x3F);
        return 4;
    }
    *cp = 0xFFFD;
    return 1;
}

std::vector<std::uint16_t> ToUtf16(const std::string& utf8) {
    std::vector<std::uint16_t> units;
    std::size_t i = 0;
    while (i < utf8.size()) {
        std::uint32_t cp = 0;
        i += DecodeUtf8Cp(utf8, i, &cp);
        if (cp >= 0x10000) {
            units.push_back(static_cast<std::uint16_t>(0xD800 + ((cp - 0x10000) >> 10)));
            units.push_back(static_cast<std::uint16_t>(0xDC00 + ((cp - 0x10000) & 0x3FF)));
        } else {
            units.push_back(static_cast<std::uint16_t>(cp));
        }
    }
    return units;
}

void WriteTvInline(io::BitWriter& w, const std::string& value) {
    WriteTvCodepage(w, value, false);
}

void WriteTuCentral(io::BitWriter& w, const std::string& value) {
    const auto units = ToUtf16(value);
    w.WriteBS(static_cast<std::int16_t>(units.size()));
    for (const auto u : units) w.WriteRS(u);
}

void WriteStringFooter(io::BitWriter& w, std::uint32_t data_size) {
    if (data_size < 0x8000) {
        w.WriteRS(static_cast<std::uint16_t>(data_size));
        return;
    }
    w.WriteRS(static_cast<std::uint16_t>((data_size >> 15) & 0x7FFF));
    w.WriteRS(static_cast<std::uint16_t>((data_size & 0x7FFF) | 0x8000));
}

std::vector<std::uint8_t> FinalizeFrame(DwgVersion version, std::int16_t type_code,
                                        io::BitWriter& body, io::BitWriter& handles) {
    const std::int64_t body_bits = body.BitPosition();
    const std::int64_t handle_bits = handles.BitPosition();
    const auto body_bytes = body.Take();
    const auto handle_bytes = handles.Take();

    io::BitWriter type_w;
    if (IsR2010Plus(version)) type_w.WriteBOT(type_code);
    else type_w.WriteBS(type_code);
    const std::int64_t type_bits = type_w.BitPosition();
    const auto type_bytes = type_w.Take();

    io::BitWriter main;
    main.AlignByte();
    const std::size_t ms_start = main.BytePosition();
    if (!IsR2010Plus(version)) {
        const std::int64_t total_bits = type_bits + 32 + body_bits + handle_bits;
        main.WriteMS(static_cast<std::uint32_t>((total_bits + 7) / 8));
        main.CopyBitsFrom(type_bytes, 0, type_bits);
        main.WriteRL(static_cast<std::uint32_t>(type_bits + 32 + body_bits));
        main.CopyBitsFrom(body_bytes, 0, body_bits);
        main.CopyBitsFrom(handle_bytes, 0, handle_bits);
        main.AlignByte();
    } else {
        const std::int64_t p = type_bits + body_bits;
        const std::int64_t q = p + handle_bits;
        const int pad = static_cast<int>((8 - (q % 8)) % 8);
        main.WriteMS(static_cast<std::uint32_t>((q + pad) / 8));
        main.WriteUMC(static_cast<std::uint32_t>(handle_bits + pad));
        main.CopyBitsFrom(type_bytes, 0, type_bits);
        main.CopyBitsFrom(body_bytes, 0, body_bits);
        main.CopyBitsFrom(handle_bytes, 0, handle_bits);
        main.AlignByte();
    }
    main.WriteCrc16DwgFrom(ms_start);
    return main.Take();
}

void WriteCommonEntityData(io::BitWriter& w, DwgVersion version,
                           const FrameContext& ctx) {
    w.WriteB(false);
    w.WriteBB(ctx.entmode);
    w.WriteBL(0);
    w.WriteB(true);
    if (version >= DwgVersion::kAc1027) w.WriteB(false);
    w.WriteBS(ctx.color);
    w.WriteBD(1.0);
    w.WriteBB(0);
    w.WriteBB(0);
    if (IsR2007Plus(version)) {
        w.WriteBB(0);
        w.WriteRC(0);
    }
    if (IsR2010Plus(version)) {
        w.WriteB(false);
        w.WriteB(false);
        w.WriteB(false);
    }
    w.WriteBS(0);
    w.WriteRC(0);
}

void WriteEntityHandleStream(io::BitWriter& w, const FrameContext& ctx) {
    if (ctx.entmode == 0) w.WriteHandleRef(4, ctx.owner_handle);
    w.WriteHandleRef(5, ctx.layer_handle);
}

void WritePaperBlockHeaderBody(io::BitWriter& w, DwgVersion version,
                               const std::string& paper_name) {
    if (IsR2007Plus(version)) {
        w.WriteBS(0);
        w.WriteB(false);
        w.WriteB(false);
        w.WriteB(false);
        w.WriteB(false);
        w.WriteB(false);
        w.WriteBL(0);
        w.WriteBD(0.0); w.WriteBD(0.0); w.WriteBD(0.0);
        w.WriteRC(0);
        w.WriteBL(0);
        w.WriteBS(0);
        w.WriteB(true);
        w.WriteRC(0);
        const std::int64_t cs = w.BitPosition();
        WriteTuCentral(w, paper_name);
        WriteTuCentral(w, "");
        WriteTuCentral(w, "");
        WriteStringFooter(w, static_cast<std::uint32_t>(w.BitPosition() - cs));
        w.WriteB(true);
        return;
    }
    WriteTvInline(w, paper_name);
    w.WriteB(true);
    w.WriteBS(0);
    w.WriteB(false);
    w.WriteB(false);
    w.WriteB(false);
    w.WriteB(false);
    w.WriteB(false);
    w.WriteB(false);
    w.WriteBL(0);
    w.WriteBD(0.0); w.WriteBD(0.0); w.WriteBD(0.0);
    WriteTvInline(w, "");
    w.WriteRC(0);
    WriteTvInline(w, "");
    w.WriteBL(0);
}

void WriteLayoutBody(io::BitWriter& w, DwgVersion version,
                     const std::string& layout_name) {
    const bool central = IsR2007Plus(version);
    std::vector<std::string> strings;
    auto tv = [&](const std::string& value) {
        if (central) strings.push_back(value);
        else WriteTvInline(w, value);
    };
    tv("");
    tv("");
    w.WriteBS(0);
    for (int i = 0; i < 6; ++i) w.WriteBD(0.0);
    tv("");
    w.WriteBD(0.0); w.WriteBD(0.0);
    w.WriteBS(0);
    w.WriteBS(0);
    w.WriteBS(0);
    w.WriteBD(0.0); w.WriteBD(0.0);
    w.WriteBD(0.0); w.WriteBD(0.0);
    w.WriteBD(0.0); w.WriteBD(0.0);
    tv("");
    w.WriteBS(0);
    w.WriteBD(0.0);
    w.WriteBD(0.0); w.WriteBD(0.0);
    w.WriteBS(0); w.WriteBS(0); w.WriteBS(0);
    tv(layout_name);
    w.WriteBS(0);
    w.WriteBS(0);
    for (int i = 0; i < 3; ++i) w.WriteBD(0.0);
    w.WriteRD(0.0); w.WriteRD(0.0);
    w.WriteRD(0.0); w.WriteRD(0.0);
    for (int i = 0; i < 9; ++i) w.WriteBD(0.0);
    w.WriteBD(0.0);
    w.WriteBS(0);
    w.WriteBD(0.0); w.WriteBD(0.0); w.WriteBD(0.0);
    w.WriteBD(0.0); w.WriteBD(0.0); w.WriteBD(0.0);
    w.WriteBL(0);
    if (central) {
        const std::int64_t cs = w.BitPosition();
        for (const auto& s : strings) WriteTuCentral(w, s);
        WriteStringFooter(w, static_cast<std::uint32_t>(w.BitPosition() - cs));
        w.WriteB(true);
    }
}

int BlBitLength(std::uint64_t v) {
    if (v == 0 || v == 256) return 2;
    if (v >= 1 && v <= 255) return 10;
    return 34;
}

bool TryReadMsField(std::span<const std::uint8_t> data, std::size_t offset,
                    std::size_t* consumed, std::uint32_t* value) {
    if (offset + 2 > data.size()) return false;
    const std::uint16_t lo = static_cast<std::uint16_t>(data[offset]) |
                              (static_cast<std::uint16_t>(data[offset + 1]) << 8);
    if ((lo & 0x8000) == 0) {
        *consumed = 2;
        *value = lo;
        return lo != 0;
    }
    if (offset + 4 > data.size()) return false;
    const std::uint16_t hi = static_cast<std::uint16_t>(data[offset + 2]) |
                              (static_cast<std::uint16_t>(data[offset + 3]) << 8);
    *consumed = 4;
    *value = static_cast<std::uint32_t>(lo & 0x7FFF) |
             (static_cast<std::uint32_t>(hi) << 15);
    return *value != 0;
}

bool SkipEedLocal(BitReader& br) {
    int guard = 0;
    while (guard++ < 4096) {
        const std::int16_t size = br.ReadBS();
        if (size < 0) return false;
        if (size == 0) return true;
        (void)br.ReadHandle();
        for (std::int16_t i = 0; i < size && !br.EndOfStream(); ++i) (void)br.ReadRC();
    }
    return false;
}

int TypeCodeBits(DwgVersion version, std::int16_t type_code) {
    io::BitWriter w;
    if (IsR2010Plus(version)) w.WriteBOT(type_code);
    else w.WriteBS(type_code);
    return static_cast<int>(w.BitPosition());
}

int HandleRefBits(int code, std::uint64_t value) {
    io::BitWriter w;
    w.WriteHandleRef(code, value);
    return static_cast<int>(w.BitPosition());
}

}

std::optional<LayoutAdditionFrames> BuildPaperLayoutFrames(
    DwgVersion version, std::uint64_t first_handle, const std::string& layout_name,
    const std::string& paper_name, std::uint64_t control_handle, const FrameContext& ctx,
    std::string* why) {
    const auto fail = [why](std::string reason) {
        if (why != nullptr) *why = std::move(reason);
        return std::nullopt;
    };
    if (version != DwgVersion::kAc1018 && version != DwgVersion::kAc1021 &&
        !IsR2010Plus(version)) {
        return fail(std::string(
            "射程外：addLayout 只在 AC1018 / AC1021 / R2010+ 目标上放行（当前目标 ") +
            std::string(VersionSignature(version)) + "；AC1015 R2000 骨架无类表 502）。");
    }
    if (layout_name.empty() ||
        layout_name.find_first_not_of(" \t\r\n") == std::string::npos) {
        return fail(std::string("射程外：addLayout 的布局名为空。"));
    }
    if (!layout_name.empty() && layout_name.front() == '*') {
        return fail(std::string(
            "射程外：addLayout 的布局名 '" + layout_name + "' 以 '*' 开头（系统名空间）。"));
    }
    if (paper_name.empty() || paper_name.front() != '*') {
        return fail(std::string("内部错误：纸面容器块名须为 *Paper_SpaceN 形。"));
    }
    if (control_handle == 0) {
        return fail(std::string(
            "射程外：addLayout 不能落笔（无 BLOCK_CONTROL 条目捕获面 ⇒ 块头登记"
            "不进块表，造出来只会被整枚丢弃）。"));
    }
    if (first_handle == 0 || first_handle + 3 < first_handle) {
        return fail(std::string("句柄批越界（首句柄为 0 或溢出）。"));
    }

    LayoutAdditionFrames out;
    out.block_header_handle = first_handle;
    out.block_begin_handle = first_handle + 1;
    out.block_end_handle = first_handle + 2;
    out.layout_handle = first_handle + 3;

    {
        io::BitWriter body;
        body.WriteHandleRef(0, out.block_header_handle);
        body.WriteBS(0);
        body.WriteBL(0);
        body.WriteB(true);
        if (version >= DwgVersion::kAc1027) body.WriteB(false);
        WritePaperBlockHeaderBody(body, version, paper_name);
        io::BitWriter handles;
        handles.WriteHandleRef(4, control_handle);
        handles.WriteHandleRef(5, 0);
        handles.WriteHandleRef(3, out.block_begin_handle);
        handles.WriteHandleRef(3, out.block_end_handle);
        handles.WriteHandleRef(5, out.layout_handle);
        out.frames.push_back({out.block_header_handle, kBlockHeaderCode,
                              FinalizeFrame(version, kBlockHeaderCode, body, handles)});
    }

    FrameContext member_ctx = ctx;
    member_ctx.entmode = 0;
    member_ctx.owner_handle = out.block_header_handle;
    const auto build_marker = [&](std::uint64_t handle, std::int16_t type_code,
                                  bool is_begin) {
        io::BitWriter body;
        body.WriteHandleRef(0, handle);
        body.WriteBS(0);
        WriteCommonEntityData(body, version, member_ctx);
        if (is_begin) {
            if (IsR2007Plus(version)) {
                const std::int64_t cs = body.BitPosition();
                WriteTuCentral(body, paper_name);
                WriteStringFooter(body, static_cast<std::uint32_t>(body.BitPosition() - cs));
                body.WriteB(true);
            } else {
                WriteTvInline(body, paper_name);
            }
        } else if (IsR2007Plus(version)) {
            body.WriteB(false);
        }
        io::BitWriter handles;
        WriteEntityHandleStream(handles, member_ctx);
        out.frames.push_back({handle, type_code,
                              FinalizeFrame(version, type_code, body, handles)});
    };
    build_marker(out.block_begin_handle, kTypeBlock, true);
    build_marker(out.block_end_handle, kTypeEndBlk, false);

    {
        io::BitWriter body;
        body.WriteHandleRef(0, out.layout_handle);
        body.WriteBS(0);
        body.WriteBL(0);
        body.WriteB(true);
        if (version >= DwgVersion::kAc1027) body.WriteB(false);
        WriteLayoutBody(body, version, layout_name);
        io::BitWriter handles;
        handles.WriteHandleRef(4, 0);
        handles.WriteHandleRef(5, 0);
        if (IsR2007Plus(version)) handles.WriteHandleRef(4, 0);
        handles.WriteHandleRef(4, out.block_header_handle);
        handles.WriteHandleRef(4, 0);
        handles.WriteHandleRef(5, 0);
        handles.WriteHandleRef(5, 0);
        out.frames.push_back({out.layout_handle, 0x52,
                              FinalizeFrame(version, 0x52, body, handles)});
    }
    return out;
}

std::optional<std::vector<std::uint8_t>> PatchBlockControlEntries(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    const BlockControlEntryDelta& delta, std::string* why) {
    const auto fail = [why](std::string reason) {
        if (why != nullptr) *why = std::move(reason);
        return std::nullopt;
    };
    std::size_t ms_consumed = 0;
    std::uint32_t ms_size = 0;
    if (!TryReadMsField(data, ms_start, &ms_consumed, &ms_size)) {
        return fail("BLOCK_CONTROL 帧 MS 字段不可读");
    }
    const std::int64_t frame_end_bit =
        static_cast<std::int64_t>(ms_start + ms_consumed + ms_size + 2) * 8;
    const std::int64_t crc_bit = frame_end_bit - 16;
    if (ms_size == 0 || crc_bit <= static_cast<std::int64_t>(ms_start) * 8 ||
        frame_end_bit > static_cast<std::int64_t>(data.size()) * 8) {
        return fail("BLOCK_CONTROL 帧界越出对象流");
    }

    std::int64_t type_start_bit = 0;
    std::int64_t data_start_bit = 0;
    std::int64_t hs = 0;
    std::int16_t type_code = 0;
    try {
        BitReader head(data);
        head.SeekBits(static_cast<std::int64_t>(ms_start) * 8);
        (void)head.ReadMS();
        type_start_bit = head.BitPosition();
        if (IsR2010Plus(version)) {
            const std::uint64_t handle_bits = head.ReadUMC();
            data_start_bit = head.BitPosition();
            type_code = head.ReadBOT();
            const std::int64_t declared = frame_end_bit - data_start_bit;
            hs = data_start_bit + (declared - static_cast<std::int64_t>(handle_bits));
        } else {
            type_code = head.ReadBS();
            const std::uint32_t bitsize = head.ReadRL();
            data_start_bit = head.BitPosition();
            hs = type_start_bit + static_cast<std::int64_t>(bitsize);
        }
    } catch (const io::BitStreamError& e) {
        return fail(std::string("BLOCK_CONTROL 帧头解不动（") + e.what() + "）");
    }
    if (type_code != kBlockControlCode) {
        return fail("落点帧不是 BLOCK_CONTROL(0x30)");
    }

    std::int64_t num_reactors = 0;
    bool xdic_missing = false;
    std::int64_t num_entries = 0;
    std::int64_t ne_bit = 0;
    std::int64_t ne_end_bit = 0;
    std::uint64_t control_handle = 0;
    try {
        BitReader br(data);
        br.SeekBits(data_start_bit);
        const auto own = br.ReadHandle();
        control_handle = own.Resolve(0);
        if (!SkipEedLocal(br)) return fail("BLOCK_CONTROL EED 解不动");
        num_reactors = br.ReadBL();
        if (num_reactors < 0 || num_reactors > 100'000) {
            return fail("BLOCK_CONTROL reactors 计数越界");
        }
        if (IsR2004Plus(version)) xdic_missing = br.ReadB();
        if (version >= DwgVersion::kAc1027) (void)br.ReadB();
        ne_bit = br.BitPosition();
        num_entries = br.ReadBL();
        ne_end_bit = br.BitPosition();
        if (IsR2007Plus(version)) (void)br.ReadB();
        if (num_entries < 1 || num_entries > 65'536) {
            return fail("BLOCK_CONTROL 条目向量空或越界（不可摘成空表）");
        }
        if (br.BitPosition() != hs) {
            return fail("BLOCK_CONTROL 主数据停点 ≠ 句柄流起点（帧式不合）");
        }
    } catch (const io::BitStreamError& e) {
        return fail(std::string("BLOCK_CONTROL 数据区走查越界（") + e.what() + "）");
    }

    struct EntryRef {
        std::int64_t start = 0;
        std::int64_t end = 0;
        int code = 0;
        std::uint64_t handle = 0;
    };
    std::vector<EntryRef> entries;
    std::int64_t entries_end_bit = 0;
    std::int64_t stream_end_bit = 0;
    try {
        BitReader hb(data);
        hb.SeekBits(hs);
        (void)hb.ReadHandle();
        for (std::int64_t i = 0; i < num_reactors; ++i) (void)hb.ReadHandle();
        if (!IsR2004Plus(version) || !xdic_missing) (void)hb.ReadHandle();
        for (std::int64_t i = 0; i < num_entries; ++i) {
            EntryRef e;
            e.start = hb.BitPosition();
            const auto ref = hb.ReadHandle();
            e.end = hb.BitPosition();
            e.code = ref.code;
            e.handle = ref.Resolve(control_handle);
            entries.push_back(e);
        }
        entries_end_bit = hb.BitPosition();
        (void)hb.ReadHandle();
        (void)hb.ReadHandle();
        stream_end_bit = hb.BitPosition();
    } catch (const io::BitStreamError& e) {
        return fail(std::string("BLOCK_CONTROL 句柄流走查越界（") + e.what() + "）");
    }
    if (stream_end_bit > crc_bit) {
        return fail("BLOCK_CONTROL 句柄流越出 CRC 边界");
    }

    std::set<std::uint64_t> remove_set(delta.remove.begin(), delta.remove.end());
    std::vector<EntryRef> kept;
    kept.reserve(entries.size());
    std::int64_t removed_bits = 0;
    for (const auto& e : entries) {
        if (remove_set.count(e.handle) != 0) {
            remove_set.erase(e.handle);
            removed_bits += e.end - e.start;
        } else {
            kept.push_back(e);
        }
    }
    if (!remove_set.empty()) {
        return fail("BLOCK_CONTROL 摘除失败：条目句柄不在向量内（一位不改）");
    }
    const std::int64_t new_count = static_cast<std::int64_t>(kept.size()) +
                                   static_cast<std::int64_t>(delta.add.size());
    if (new_count < 1) return fail("BLOCK_CONTROL 条目向量至少保留一枚");
    if (BlBitLength(static_cast<std::uint64_t>(new_count)) !=
        static_cast<int>(ne_end_bit - ne_bit)) {
        return fail("BLOCK_CONTROL num_entries 位宽变化（0/255 边界），本刀不同宽不落");
    }
    for (const auto h : delta.add) {
        if (h == 0) return fail("BLOCK_CONTROL 新条目句柄为 0");
    }
    if (!delta.add.empty() && kept.empty()) {
        return fail("BLOCK_CONTROL 追加失败：向量内无末枚绝对形引用可沿用");
    }
    const int add_code = delta.add.empty() ? 0 : kept.back().code;
    if (!delta.add.empty() && add_code != 0 && add_code != 2 && add_code != 3 &&
        add_code != 4 && add_code != 5) {
        return fail("BLOCK_CONTROL 追加失败：末枚条目引用码非绝对形（0/2/3/4/5）");
    }

    io::BitWriter content;
    content.CopyBitsFrom(data, data_start_bit, ne_bit - data_start_bit);
    content.WriteBL(static_cast<std::uint32_t>(new_count));
    std::int64_t cursor = ne_end_bit;
    for (const auto& e : kept) {
        content.CopyBitsFrom(data, cursor, e.start - cursor);
        content.CopyBitsFrom(data, e.start, e.end - e.start);
        cursor = e.end;
    }
    for (const auto h : delta.add) content.WriteHandleRef(add_code, h);
    content.CopyBitsFrom(data, entries_end_bit, stream_end_bit - entries_end_bit);
    const std::int64_t content_bits = content.BitPosition();
    const auto content_bytes = content.Take();

    const std::int64_t main_data_bits = hs - data_start_bit;
    const std::int64_t old_handle_bits = stream_end_bit - hs;
    std::int64_t new_handle_bits = old_handle_bits;
    for (const auto h : delta.add) new_handle_bits += HandleRefBits(add_code, h);
    new_handle_bits -= removed_bits;
    const int type_bits = TypeCodeBits(version, type_code);

    io::BitWriter main;
    main.AlignByte();
    const std::size_t out_ms_start = main.BytePosition();
    if (!IsR2010Plus(version)) {
        const std::int64_t total_bits = type_bits + 32 + main_data_bits + new_handle_bits;
        main.WriteMS(static_cast<std::uint32_t>((total_bits + 7) / 8));
        io::BitWriter tw;
        tw.WriteBS(type_code);
        const auto tb = tw.Take();
        main.CopyBitsFrom(tb, 0, type_bits);
        main.WriteRL(static_cast<std::uint32_t>(type_bits + 32 + main_data_bits));
        main.CopyBitsFrom(content_bytes, 0, content_bits);
        main.AlignByte();
    } else {
        const std::int64_t q = type_bits + main_data_bits + new_handle_bits;
        const int pad = static_cast<int>((8 - (q % 8)) % 8);
        main.WriteMS(static_cast<std::uint32_t>((q + pad) / 8));
        main.WriteUMC(static_cast<std::uint32_t>(new_handle_bits + pad));
        io::BitWriter tw;
        tw.WriteBOT(type_code);
        const auto tb = tw.Take();
        main.CopyBitsFrom(tb, 0, type_bits);
        main.CopyBitsFrom(content_bytes, 0, content_bits);
        main.AlignByte();
    }
    main.WriteCrc16DwgFrom(out_ms_start);
    return main.Take();
}

}
