#include "dwg/core/objects/edit_ops.hpp"

#include <cmath>
#include <string>
#include <vector>

#include "dwg/core/compat/gbk.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "reader/entity_type_codes.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {
namespace {

using entity_type_codes_internal::kTypeArc;
using entity_type_codes_internal::kTypeBlock;
using entity_type_codes_internal::kTypeCircle;
using entity_type_codes_internal::kTypeEndBlk;
using entity_type_codes_internal::kTypeLine;
using entity_type_codes_internal::kTypeMText;
using entity_type_codes_internal::kTypeText;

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

std::vector<std::uint8_t> EncodeCodepage(const std::string& value) {
    bool ascii = true;
    for (const char c : value) {
        if (static_cast<std::uint8_t>(c) > 0x7F) { ascii = false; break; }
    }
    if (ascii) return std::vector<std::uint8_t>(value.begin(), value.end());
    std::vector<std::uint8_t> gbk;
    bool ok = true;
    std::size_t i = 0;
    while (i < value.size()) {
        std::uint32_t cp = 0;
        i += DecodeUtf8Cp(value, i, &cp);
        if (cp < 0x80) {
            gbk.push_back(static_cast<std::uint8_t>(cp));
            continue;
        }
        const std::uint16_t code = compat::UnicodeToGbk(cp);
        if (code == 0) { ok = false; break; }
        gbk.push_back(static_cast<std::uint8_t>(code >> 8));
        gbk.push_back(static_cast<std::uint8_t>(code & 0xFF));
    }
    if (ok) {
        std::string back;
        if (compat::TryDecodeGbk(gbk, back) && back == value) return gbk;
    }
    return std::vector<std::uint8_t>(value.begin(), value.end());
}

void WriteTvInline(io::BitWriter& w, const std::string& value) {
    const auto bytes = EncodeCodepage(value);
    w.WriteBS(static_cast<std::int16_t>(bytes.size()));
    for (const auto b : bytes) w.WriteRC(b);
}

void WriteTuCentral(io::BitWriter& w, const std::string& value) {
    const auto units = ToUtf16(value);
    if (units.empty()) {
        w.WriteBS(0);
        return;
    }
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
    if (IsR2010Plus(version)) {
        type_w.WriteBOT(type_code);
    } else {
        type_w.WriteBS(type_code);
    }
    const std::int64_t type_bits = type_w.BitPosition();
    auto type_bytes = type_w.Take();

    io::BitWriter main;
    main.AlignByte();
    const std::size_t ms_start = main.BytePosition();
    if (!IsR2010Plus(version)) {
        const std::int64_t total_bits = type_bits + 32 + body_bits + handle_bits;
        const std::uint32_t size = static_cast<std::uint32_t>((total_bits + 7) / 8);
        main.WriteMS(size);
        main.CopyBitsFrom(type_bytes, 0, type_bits);
        main.WriteRL(static_cast<std::uint32_t>(type_bits + 32 + body_bits));
        main.CopyBitsFrom(body_bytes, 0, body_bits);
        main.CopyBitsFrom(handle_bytes, 0, handle_bits);
        main.AlignByte();
    } else {
        const std::int64_t p = type_bits + body_bits;
        const std::int64_t q = p + handle_bits;
        const int pad = static_cast<int>((8 - (q % 8)) % 8);
        const std::uint32_t size = static_cast<std::uint32_t>((q + pad) / 8);
        const std::uint32_t hs = static_cast<std::uint32_t>(handle_bits + pad);
        if (size == 0) return {};
        main.WriteMS(size);
        main.WriteUMC(hs);
        main.CopyBitsFrom(type_bytes, 0, type_bits);
        main.CopyBitsFrom(body_bytes, 0, body_bits);
        main.CopyBitsFrom(handle_bytes, 0, handle_bits);
        main.AlignByte();
    }
    main.WriteCrc16DwgFrom(ms_start);
    return main.Take();
}

int HandleRefBits(int code, std::uint64_t value) {
    io::BitWriter w;
    w.WriteHandleRef(code, value);
    return static_cast<int>(w.BitPosition());
}

int TypeCodeBits(DwgVersion version, std::int16_t type_code) {
    io::BitWriter w;
    if (IsR2010Plus(version)) {
        w.WriteBOT(type_code);
    } else {
        w.WriteBS(type_code);
    }
    return static_cast<int>(w.BitPosition());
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

void WriteBlockHeaderBody(io::BitWriter& w, DwgVersion version, const std::string& name,
                          double base_x, double base_y, std::size_t num_owned) {
    if (IsR2007Plus(version)) {
        w.WriteBS(0);
        w.WriteB(false);
        w.WriteB(false);
        w.WriteB(false);
        w.WriteB(false);
        w.WriteB(false);
        w.WriteBL(static_cast<std::uint32_t>(num_owned));
        w.WriteBD(base_x); w.WriteBD(base_y); w.WriteBD(0.0);
        w.WriteRC(0);
        w.WriteBL(0);
        w.WriteBS(0);
        w.WriteB(true);
        w.WriteRC(0);
        const std::int64_t cs = w.BitPosition();
        WriteTuCentral(w, name);
        WriteTuCentral(w, "");
        WriteTuCentral(w, "");
        WriteStringFooter(w, static_cast<std::uint32_t>(w.BitPosition() - cs));
        w.WriteB(true);
        return;
    }
    WriteTvInline(w, name);
    w.WriteB(true);
    w.WriteBS(0);
    w.WriteB(false);
    w.WriteB(false);
    w.WriteB(false);
    w.WriteB(false);
    w.WriteB(false);
    w.WriteB(false);
    w.WriteBL(static_cast<std::uint32_t>(num_owned));
    w.WriteBD(base_x); w.WriteBD(base_y); w.WriteBD(0.0);
    WriteTvInline(w, "");
    w.WriteRC(0);
    WriteTvInline(w, "");
    w.WriteBL(0);
}

void WriteBlockHeaderHandleStream(io::BitWriter& w, std::uint64_t control_handle,
                                  std::uint64_t begin_handle, std::uint64_t end_handle,
                                  const std::vector<std::uint64_t>& owned) {
    w.WriteHandleRef(4, control_handle);
    w.WriteHandleRef(5, 0);
    w.WriteHandleRef(3, begin_handle);
    for (const auto h : owned) w.WriteHandleRef(3, h);
    w.WriteHandleRef(3, end_handle);
    w.WriteHandleRef(5, 0);
}

int BlBitLength(std::uint64_t v) {
    if (v == 0 || v == 256) return 2;
    if (v >= 1 && v <= 255) return 10;
    return 34;
}

bool SkipEedLocal(io::BitReader& br) {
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

}

std::optional<BlockDefinitionFrames> BuildBlockDefinitionFrames(
    DwgVersion version, std::uint64_t first_handle, const EditOp& op,
    std::uint64_t control_handle, const FrameContext& ctx, std::string* why) {
    const auto fail = [why](std::string reason) {
        if (why != nullptr) *why = std::move(reason);
        return std::nullopt;
    };

    if (version != DwgVersion::kAc1018 && version != DwgVersion::kAc1021 &&
        !IsR2010Plus(version)) {
        return fail(std::string(
            "射程外：addBlockDefinition 只在 AC1018 / AC1021 / R2010+ 目标上放行（当前目标 ") +
            std::string(VersionSignature(version)) +
            "）—— AC1015 是 R2000 骨架（无 BL num_owned），未取证。");
    }
    if (op.block_name.empty() ||
        op.block_name.find_first_not_of(" \t\r\n") == std::string::npos) {
        return fail(std::string("射程外：addBlockDefinition 的块名为空。"));
    }
    if (op.block_name[0] == '*') {
        return fail(std::string(
            "射程外：addBlockDefinition 的块名 '" + op.block_name +
            "' 以 '*' 开头（'*' 是匿名/系统块命名空间，如 *D 尺寸块、*Model_Space）"
            "——具名块须用普通名。"));
    }
    if (op.block_items.empty()) {
        return fail(std::string(
            "射程外：addBlockDefinition 的 members 为空（块定义至少要有一枚成员实体）。"));
    }
    if (!std::isfinite(op.base_x) || !std::isfinite(op.base_y)) {
        return fail(std::string("射程外：addBlockDefinition 的基准点不是有限数。"));
    }
    for (const auto& it : op.block_items) {
        if ((it.kind == BlockDefItem::Kind::kCircle || it.kind == BlockDefItem::Kind::kArc) &&
            (!std::isfinite(it.x1) || !std::isfinite(it.y1) || !std::isfinite(it.radius) ||
             it.radius <= 0.0)) {
            return fail(std::string(
                "射程外：addBlockDefinition 的 circle/arc 圆心/半径非法（半径须为正数）。"));
        }
        if (it.kind == BlockDefItem::Kind::kArc &&
            (!std::isfinite(it.start_angle) || !std::isfinite(it.end_angle))) {
            return fail(std::string("射程外：addBlockDefinition 的 arc 角度不是有限数。"));
        }
        if (it.kind == BlockDefItem::Kind::kLine &&
            (!std::isfinite(it.x1) || !std::isfinite(it.y1) || !std::isfinite(it.x2) ||
             !std::isfinite(it.y2))) {
            return fail(std::string("射程外：addBlockDefinition 的 line 端点不是有限数。"));
        }
        if (it.kind == BlockDefItem::Kind::kText || it.kind == BlockDefItem::Kind::kMText) {
            if (it.text.empty()) {
                return fail(std::string("射程外：addBlockDefinition 的 text/mtext 正文为空。"));
            }
            if (!std::isfinite(it.x1) || !std::isfinite(it.y1) || !std::isfinite(it.height) ||
                it.height < 0.0 || !std::isfinite(it.rotation)) {
                return fail(std::string(
                    "射程外：addBlockDefinition 的 text/mtext 参数含 NaN/Inf 或字高为负。"));
            }
        }
    }
    if (control_handle == 0) {
        return fail(std::string(
            "射程外：addBlockDefinition 不能落笔（无 BLOCK_CONTROL 条目捕获面 ⇒ "
            "块头登记不进块表，造出来只会被整枚丢弃）。"));
    }
    if (first_handle == 0) return fail(std::string("句柄为 0"));

    BlockDefinitionFrames out;
    out.block_header_handle = first_handle;
    out.block_begin_handle = first_handle + 1;
    out.block_end_handle = first_handle + 2;
    std::uint64_t next = first_handle + 3;
    for (std::size_t i = 0; i < op.block_items.size(); ++i) out.member_handles.push_back(next++);

    {
        io::BitWriter body;
        body.WriteHandleRef(0, out.block_header_handle);
        body.WriteBS(0);
        body.WriteBL(0);
        body.WriteB(true);
        if (version >= DwgVersion::kAc1027) body.WriteB(false);
        WriteBlockHeaderBody(body, version, op.block_name, op.base_x, op.base_y,
                             out.member_handles.size());
        io::BitWriter handles;
        WriteBlockHeaderHandleStream(handles, control_handle, out.block_begin_handle,
                                     out.block_end_handle, out.member_handles);
        out.frames.push_back(FinalizeFrame(version, kBlockHeaderCode, body, handles));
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
                WriteTuCentral(body, op.block_name);
                WriteStringFooter(body, static_cast<std::uint32_t>(body.BitPosition() - cs));
                body.WriteB(true);
            } else {
                WriteTvInline(body, op.block_name);
            }
        } else if (IsR2007Plus(version)) {
            body.WriteB(false);
        }
        io::BitWriter handles;
        WriteEntityHandleStream(handles, member_ctx);
        out.frames.push_back(FinalizeFrame(version, type_code, body, handles));
    };
    build_marker(out.block_begin_handle, kTypeBlock, true);
    build_marker(out.block_end_handle, kTypeEndBlk, false);

    for (std::size_t i = 0; i < op.block_items.size(); ++i) {
        const auto& it = op.block_items[i];
        EditOp member;
        std::int16_t type_code = 0;
        switch (it.kind) {
            case BlockDefItem::Kind::kLine:
                member.kind = EditOp::Kind::kAddLine;
                member.x1 = it.x1; member.y1 = it.y1;
                member.x2 = it.x2; member.y2 = it.y2;
                type_code = kTypeLine;
                break;
            case BlockDefItem::Kind::kCircle:
                member.kind = EditOp::Kind::kAddCircle;
                member.x1 = it.x1; member.y1 = it.y1;
                member.radius = it.radius;
                type_code = kTypeCircle;
                break;
            case BlockDefItem::Kind::kArc:
                member.kind = EditOp::Kind::kAddArc;
                member.x1 = it.x1; member.y1 = it.y1;
                member.radius = it.radius;
                member.start_angle = it.start_angle;
                member.end_angle = it.end_angle;
                type_code = kTypeArc;
                break;
            case BlockDefItem::Kind::kText:
                member.kind = EditOp::Kind::kAddText;
                member.x1 = it.x1; member.y1 = it.y1;
                member.text = it.text;
                member.height = it.height;
                member.rotation = it.rotation;
                type_code = kTypeText;
                break;
            case BlockDefItem::Kind::kMText:
                member.kind = EditOp::Kind::kAddMText;
                member.x1 = it.x1; member.y1 = it.y1;
                member.text = it.text;
                member.height = it.height;
                member.rotation = it.rotation;
                member.attachment = 5;
                type_code = kTypeMText;
                break;
        }
        std::string member_why;
        out.member_type_codes.push_back(type_code);
        auto frame = BuildEntityFrame(version, out.member_handles[i], type_code, member,
                                      member_ctx, &member_why);
        if (!frame) {
            return fail(std::string("射程外：addBlockDefinition 成员帧发射失败：") +
                        (member_why.empty() ? "未知" : member_why));
        }
        out.frames.push_back(std::move(*frame));
    }
    return out;
}

std::optional<std::vector<std::uint8_t>> PatchBlockControlAddEntries(
    const std::vector<std::uint8_t>& objects, const ObjectFrame& control_frame,
    DwgVersion version, const std::vector<std::uint64_t>& new_entry_handles,
    std::string* why) {
    const auto fail = [why](std::string reason) {
        if (why != nullptr) *why = std::move(reason);
        return std::nullopt;
    };
    if (control_frame.TypeCode() != kBlockControlCode) {
        return fail(std::string("块表登记失败：落点帧不是 BLOCK_CONTROL(0x30)。"));
    }
    const std::int64_t add_count = static_cast<std::int64_t>(new_entry_handles.size());
    if (add_count == 0) {
        return fail(std::string("块表登记失败：新增条目批为空，无可登记项。"));
    }

    std::size_t obj_start = control_frame.BodyStart();
    std::uint32_t bitsize = 0;
    std::int64_t data_start_bit = 0;
    if (IsR2010Plus(version)) {
        io::BitReader hb(objects, control_frame.BodyStart());
        const std::uint64_t handlestream = hb.ReadUMC();
        obj_start = hb.BytePosition();
        const std::uint64_t declared_bits =
            static_cast<std::uint64_t>(control_frame.BodyEnd() > obj_start
                                           ? control_frame.BodyEnd() - obj_start
                                           : 0) * 8;
        const std::uint64_t bits =
            handlestream <= declared_bits ? declared_bits - handlestream : 0;
        bitsize = static_cast<std::uint32_t>(bits < declared_bits ? bits : declared_bits);
        data_start_bit = static_cast<std::int64_t>(obj_start) * 8 +
                         TypeCodeBits(version, control_frame.TypeCode());
    } else {
        io::BitReader rl(objects);
        rl.SeekBits(control_frame.TypeEndBit());
        bitsize = static_cast<std::uint32_t>(rl.ReadRL());
        data_start_bit = control_frame.TypeEndBit() + 32;
    }
    const std::int64_t hs = static_cast<std::int64_t>(obj_start) * 8 + bitsize;
    const std::int64_t data_end_bit = static_cast<std::int64_t>(control_frame.BodyEnd()) * 8;
    if (hs <= data_start_bit || data_end_bit < hs) {
        return fail(std::string("块表登记失败：BLOCK_CONTROL 帧锚不合（数据区/句柄流越界）。"));
    }

    io::BitReader br(objects);
    br.SeekBits(data_start_bit);
    (void)br.ReadHandle();
    if (!SkipEedLocal(br)) return fail(std::string("块表登记失败：EED 解不开。"));
    const std::int64_t num_reactors = br.ReadBL();
    if (num_reactors < 0 || num_reactors > 100'000) {
        return fail(std::string("块表登记失败：num_reactors 越界。"));
    }
    bool xdic_missing = false;
    if (IsR2004Plus(version)) xdic_missing = br.ReadB();
    if (version == DwgVersion::kAc1027 || version == DwgVersion::kAc1032) (void)br.ReadB();
    const std::int64_t ne_bit = br.BitPosition();
    const std::int64_t num_entries = br.ReadBL();
    const int ne_bits = static_cast<int>(br.BitPosition() - ne_bit);
    if (IsR2007Plus(version)) (void)br.ReadB();
    if (br.BitPosition() != hs) {
        return fail(std::string("块表登记失败：主数据停点 ≠ 句柄流起点（帧式不合）。"));
    }

    io::BitReader hb(objects);
    hb.SeekBits(hs);
    (void)hb.ReadHandle();
    for (std::int64_t i = 0; i < num_reactors; ++i) (void)hb.ReadHandle();
    if (!IsR2004Plus(version) || !xdic_missing) (void)hb.ReadHandle();
    if (num_entries <= 0 || num_entries > 65'536) {
        return fail(std::string("块表登记失败：条目向量空（num_entries ≤ 0），不可插。"));
    }
    int last_code = -1;
    for (std::int64_t i = 0; i < num_entries; ++i) {
        const auto ref = hb.ReadHandle();
        last_code = ref.code;
    }
    const std::int64_t entries_end_bit = hb.BitPosition();

    for (int i = 0; i < 2; ++i) (void)hb.ReadHandle();
    const std::int64_t stream_end_bit = hb.BitPosition();
    if (stream_end_bit > data_end_bit) {
        return fail(std::string("块表登记失败：句柄流越出帧尾。"));
    }

    if (BlBitLength(static_cast<std::uint64_t>(num_entries + add_count)) != ne_bits) {
        return fail(std::string(
            "块表登记失败：num_entries 加 " + std::to_string(add_count) +
            " 后位宽变化（0/255/65535 边界），本刀不同宽不落。"));
    }
    if (last_code != 0 && last_code != 2 && last_code != 3 && last_code != 4 &&
        last_code != 5) {
        return fail(std::string("块表登记失败：末枚条目引用码非绝对形（0/2/3/4/5），不落。"));
    }

    int new_ref_bits = 0;
    for (const auto h : new_entry_handles) new_ref_bits += HandleRefBits(last_code, h);
    const std::int64_t main_data_bits = hs - data_start_bit;
    const std::int64_t handle_bits = (stream_end_bit - hs) + new_ref_bits;
    const int type_bits = TypeCodeBits(version, control_frame.TypeCode());

    io::BitWriter content;
    content.CopyBitsFrom(objects, data_start_bit, ne_bit - data_start_bit);
    content.WriteBL(static_cast<std::uint32_t>(num_entries + add_count));
    content.CopyBitsFrom(objects, ne_bit + ne_bits, entries_end_bit - (ne_bit + ne_bits));
    for (const auto h : new_entry_handles) content.WriteHandleRef(last_code, h);
    content.CopyBitsFrom(objects, entries_end_bit, stream_end_bit - entries_end_bit);
    const std::int64_t content_bits = content.BitPosition();
    const auto content_bytes = content.Take();

    io::BitWriter main;
    main.AlignByte();
    const std::size_t ms_start = main.BytePosition();
    if (!IsR2010Plus(version)) {
        const std::int64_t total_bits = type_bits + 32 + main_data_bits + handle_bits;
        const std::uint32_t size = static_cast<std::uint32_t>((total_bits + 7) / 8);
        main.WriteMS(size);
        {
            io::BitWriter tw;
            tw.WriteBS(control_frame.TypeCode());
            auto tb = tw.Take();
            main.CopyBitsFrom(tb, 0, type_bits);
        }
        main.WriteRL(static_cast<std::uint32_t>(type_bits + 32 + main_data_bits));
        main.CopyBitsFrom(content_bytes, 0, content_bits);
        main.AlignByte();
    } else {
        const std::int64_t p = type_bits + main_data_bits;
        const std::int64_t q = p + handle_bits;
        const int pad = static_cast<int>((8 - (q % 8)) % 8);
        const std::uint32_t size = static_cast<std::uint32_t>((q + pad) / 8);
        const std::uint32_t hs_bits = static_cast<std::uint32_t>(handle_bits + pad);
        main.WriteMS(size);
        main.WriteUMC(hs_bits);
        {
            io::BitWriter tw;
            tw.WriteBOT(control_frame.TypeCode());
            auto tb = tw.Take();
            main.CopyBitsFrom(tb, 0, type_bits);
        }
        main.CopyBitsFrom(content_bytes, 0, content_bits);
        main.AlignByte();
    }
    main.WriteCrc16DwgFrom(ms_start);
    return main.Take();
}

std::optional<std::vector<std::uint8_t>> PatchBlockControlAddEntry(
    const std::vector<std::uint8_t>& objects, const ObjectFrame& control_frame,
    DwgVersion version, std::uint64_t new_entry_handle, std::string* why) {
    return PatchBlockControlAddEntries(objects, control_frame, version,
                                       {new_entry_handle}, why);
}

}
