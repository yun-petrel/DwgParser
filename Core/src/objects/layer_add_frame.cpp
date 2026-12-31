#include "dwg/core/objects/layer_add_frame.hpp"

#include <algorithm>
#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/format/target_shape.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/frame_tail_pad.hpp"
#include "dwg/core/objects/object_head_writer.hpp"
#include "named_object_reencoder_internal.hpp"
#include "reader/entity_reader_families.hpp"
#include "string_region_writer.hpp"
#include "tv_codepage.hpp"

namespace dwg::core::objects {
namespace {

using io::BitReader;
using io::BitWriter;

constexpr std::int16_t kBlockControlCode = 0x30;
constexpr std::int16_t kLayerControlCode = 0x32;
constexpr std::int16_t kLayerRecordCode = 0x33;

int TypeCodeBits(DwgVersion version, std::int16_t code) {
    BitWriter w;
    if (IsR2010Plus(version)) w.WriteBOT(code);
    else w.WriteBS(code);
    return static_cast<int>(w.BitPosition());
}

int HandleRefBits(int code, std::uint64_t value) {
    BitWriter w;
    w.WriteHandleRef(code, value);
    return static_cast<int>(w.BitPosition());
}

int BlBitLength(std::uint64_t v) {
    if (v == 0 || v == 256) return 2;
    if (v >= 1 && v <= 255) return 10;
    return 34;
}

std::vector<std::uint8_t> FinalizeLayerFrame(DwgVersion version, BitWriter& body,
                                             BitWriter& handles) {
    const std::int64_t body_bits = body.BitPosition();
    const std::int64_t handle_bits = handles.BitPosition();
    const auto body_bytes = body.Take();
    const auto handle_bytes = handles.Take();
    const int type_bits = TypeCodeBits(version, kLayerRecordCode);

    BitWriter type_w;
    if (IsR2010Plus(version)) type_w.WriteBOT(kLayerRecordCode);
    else type_w.WriteBS(kLayerRecordCode);
    const auto type_bytes = type_w.Take();

    BitWriter out;
    out.AlignByte();
    const std::size_t ms_start = out.BytePosition();
    if (!IsR2010Plus(version)) {
        const std::int64_t total = type_bits + 32 + body_bits + handle_bits;
        out.WriteMS(static_cast<std::uint32_t>((total + 7) / 8));
        out.CopyBitsFrom(type_bytes, 0, type_bits);
        out.WriteRL(static_cast<std::uint32_t>(type_bits + 32 + body_bits));
        out.CopyBitsFrom(body_bytes, 0, body_bits);
        out.CopyBitsFrom(handle_bytes, 0, handle_bits);
    } else {
        const std::int64_t q = type_bits + body_bits + handle_bits;
        const int pad = static_cast<int>((8 - (q % 8)) % 8);
        out.WriteMS(static_cast<std::uint32_t>((q + pad) / 8));
        out.WriteUMC(static_cast<std::uint32_t>(handle_bits + pad));
        out.CopyBitsFrom(type_bytes, 0, type_bits);
        out.CopyBitsFrom(body_bytes, 0, body_bits);
        out.CopyBitsFrom(handle_bytes, 0, handle_bits);
        for (int i = 0; i < pad; ++i) out.WriteB(TargetPadsWithOne(version));
    }
    out.AlignByte();
    out.WriteCrc16DwgFrom(ms_start);
    return out.Take();
}

bool ReadFixedEnvelope(std::span<const std::uint8_t> data, std::size_t ms_start,
                       DwgVersion version, std::int16_t expect_code,
                       named_object_detail::FrameEnvelope* env, std::string* why) {
    const auto fail = [why](const char* reason) {
        if (why != nullptr) *why = reason;
        return false;
    };
    named_object_detail::FrameEnvelope e;
    if (!named_object_detail::TryReadEnvelope(data, ms_start, version, nullptr, &e, why))
        return false;
    if (e.raw_type_code != expect_code)
        return fail(expect_code == kLayerControlCode ? "落点帧不是 LAYER_CONTROL(0x32)"
                                                     : "模板帧不是 LAYER(0x33)");
    *env = e;
    return true;
}

}

std::optional<LayerAdditionFrame> BuildLayerRecordFrame(
    DwgVersion version, std::uint64_t handle, const std::string& name,
    std::int16_t color, std::uint64_t ltype_handle, std::uint64_t control_handle,
    std::span<const std::uint8_t> objects, std::size_t template_ms_start, std::string* why) {
    const auto fail = [why](std::string reason) {
        if (why != nullptr) *why = std::move(reason);
        return std::nullopt;
    };
    if (handle == 0 || control_handle == 0 || ltype_handle == 0)
        return fail("LAYER 合成帧句柄/宿主/线型句柄不得为 0");
    if (name.empty() || color < 1 || color > 255)
        return fail("LAYER 合成帧层名或颜色非法");
    if (version == DwgVersion::kAc1015)
        return fail("AC1015/R2000 的 LAYER 合成帧不在本件射程（须走 R2000 专属腿）");

    named_object_detail::FrameEnvelope env;
    if (!ReadFixedEnvelope(objects, template_ms_start, version, kLayerRecordCode, &env, why))
        return fail(std::string("模板 LAYER 帧信封解不动：") + (why != nullptr ? *why : ""));
    ObjectHead head;
    std::string head_why;
    if (!TryParseObjectHead(objects, env.body_bit, version, &head, &head_why))
        return fail("模板 LAYER 公共头解不动：" + head_why);
    named_object_detail::HandleStreamHead hs_head;
    try {
        BitReader hb(objects);
        hb.SeekBits(env.hs);
        named_object_detail::ReadHandleStreamHead(hb, version, head, &hs_head);
    } catch (const io::BitStreamError& ex) {
        return fail(std::string("模板 LAYER 句柄流公共段解不动：") + ex.what());
    }

    BitWriter body;
    body.WriteHandleRef(0, handle);
    body.WriteBS(0);
    body.WriteBL(0);
    if (IsR2004Plus(version)) body.WriteB(head.is_xdic_missing);
    if (version == DwgVersion::kAc1027 || version == DwgVersion::kAc1032)
        body.WriteB(head.has_ds_data);

    constexpr std::int16_t kFlagPlot = 16;
    if (IsR2007Plus(version)) {
        body.WriteBS(0);
        body.WriteBS(kFlagPlot);
        body.WriteBS(0);
        body.WriteBL(0xC3000000u | static_cast<std::uint32_t>(color));
        body.WriteRC(0);
        const auto region = EmitStringRegion(body, {name});
        if (!region.has_strings || region.hs_local <= 0)
            return fail("新 LAYER 帧 TU 串区不可表达");
    } else {
        WriteTvCodepage(body, name, false);
        body.WriteB(true);
        body.WriteBS(0);
        body.WriteB(false);
        body.WriteBS(kFlagPlot);
        if (version == DwgVersion::kAc1015) {
            body.WriteBS(color);
        } else {
            body.WriteBS(0);
            body.WriteBL(0xC3000000u | static_cast<std::uint32_t>(color));
            body.WriteRC(0);
        }
    }

    BitWriter handles;
    named_object_detail::WriteHandleStreamHead(
        handles, hs_head, head, format::TargetShape::ForVersion(version));
    const bool r2013 = version == DwgVersion::kAc1027 || version == DwgVersion::kAc1032;
    handles.WriteHandleRef(5, 0);
    handles.WriteHandleRef(5, 0);
    if (IsR2007Plus(version)) handles.WriteHandleRef(5, 0);
    handles.WriteHandleRef(5, ltype_handle);
    if (r2013) handles.WriteHandleRef(5, 0);

    LayerAdditionFrame out;
    out.handle = handle;
    out.bytes = FinalizeLayerFrame(version, body, handles);
    if (out.bytes.size() < 4) return fail("新 LAYER 帧装壳失败");
    return out;
}

namespace {

std::optional<std::vector<std::uint8_t>> PatchControlEntries(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    std::int16_t code, const char* label, int trailing,
    const LayerControlEntryDelta& delta, std::string* why) {
    const auto fail = [why, label](std::string reason) {
        if (why != nullptr) *why = std::string(label) + "：" + std::move(reason);
        return std::nullopt;
    };
    named_object_detail::FrameEnvelope env;
    if (!ReadFixedEnvelope(data, ms_start, version, code, &env, why))
        return fail(std::string("帧信封解不动：") + (why != nullptr ? *why : ""));
    const std::int64_t crc_bit = (env.frame_end - 2) * 8;

    std::int64_t num_reactors = 0;
    bool xdic_missing = false;
    std::int64_t num_entries = 0;
    std::int64_t ne_bit = 0;
    std::int64_t ne_end_bit = 0;
    const std::int64_t data_start_bit = env.body_bit;
    try {
        BitReader br(data);
        br.SeekBits(data_start_bit);
        (void)br.ReadHandle();
        if (!families::SkipEed(br)) return fail("EED 解不动");
        num_reactors = br.ReadBL();
        if (num_reactors < 0 || num_reactors > 100'000) return fail("reactors 计数越界");
        if (IsR2004Plus(version)) xdic_missing = br.ReadB();
        if (version == DwgVersion::kAc1027 || version == DwgVersion::kAc1032)
            (void)br.ReadB();
        ne_bit = br.BitPosition();
        num_entries = br.ReadBL();
        ne_end_bit = br.BitPosition();
        if (IsR2007Plus(version) && br.ReadB())
            return fail("带集中串区（本刀不搬串区）");
        if (num_entries < 1 || num_entries > 65'536)
            return fail("条目向量空或越界");
        if (br.BitPosition() != env.hs)
            return fail("主数据停点 ≠ 句柄流起点");
    } catch (const io::BitStreamError& ex) {
        return fail(std::string("数据区走查越界：") + ex.what());
    }

    struct EntryRef {
        std::int64_t start = 0;
        std::int64_t end = 0;
        int code = 0;
        std::uint64_t handle = 0;
    };
    std::vector<EntryRef> entries;
    std::int64_t first_entry_bit = 0;
    std::int64_t entries_end_bit = 0;
    std::int64_t stream_end_bit = 0;
    std::uint64_t control_handle = 0;
    try {
        BitReader hb(data);
        hb.SeekBits(env.hs);
        const auto own = hb.ReadHandle();
        control_handle = own.Resolve(0);
        for (std::int64_t i = 0; i < num_reactors; ++i) (void)hb.ReadHandle();
        if (!IsR2004Plus(version) || !xdic_missing) (void)hb.ReadHandle();
        entries.reserve(static_cast<std::size_t>(num_entries));
        for (std::int64_t i = 0; i < num_entries; ++i) {
            EntryRef e;
            e.start = hb.BitPosition();
            if (i == 0) first_entry_bit = e.start;
            const auto ref = hb.ReadHandle();
            e.end = hb.BitPosition();
            e.code = ref.code;
            e.handle = ref.Resolve(control_handle);
            entries.push_back(e);
        }
        entries_end_bit = hb.BitPosition();
        for (int i = 0; i < trailing; ++i) (void)hb.ReadHandle();
        stream_end_bit = hb.BitPosition();
    } catch (const io::BitStreamError& ex) {
        return fail(std::string("句柄流走查越界：") + ex.what());
    }
    if (stream_end_bit > crc_bit || crc_bit - stream_end_bit >= 8)
        return fail("句柄流未恰贴 CRC 边界");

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
    if (!remove_set.empty())
        return fail("摘除失败：条目句柄不在向量内（一位不改）");
    const std::int64_t new_count =
        static_cast<std::int64_t>(kept.size()) + static_cast<std::int64_t>(delta.add.size());
    if (new_count < 1) return fail("条目向量至少保留一枚");
    if (BlBitLength(static_cast<std::uint64_t>(new_count)) !=
        static_cast<int>(ne_end_bit - ne_bit))
        return fail("num_entries 位宽变化（0/255 边界），本刀不同宽不落");
    if (kept.empty())
        return fail("追加失败：向量内无末枚绝对形引用可沿用");
    for (const auto h : delta.add) {
        if (h == 0) return fail("新条目句柄为 0");
    }
    const int add_code = delta.add.empty() ? 0 : kept.back().code;
    if (!delta.add.empty() && add_code != 0 && add_code != 2 && add_code != 3 &&
        add_code != 4 && add_code != 5)
        return fail("追加失败：末枚条目引用码非绝对形（0/2/3/4/5）");

    BitWriter content;
    content.CopyBitsFrom(data, data_start_bit, ne_bit - data_start_bit);
    content.WriteBL(static_cast<std::uint32_t>(new_count));
    content.CopyBitsFrom(data, ne_end_bit, first_entry_bit - ne_end_bit);
    for (const auto& e : kept)
        content.CopyBitsFrom(data, e.start, e.end - e.start);
    for (const auto h : delta.add)
        content.WriteHandleRef(add_code, h);
    content.CopyBitsFrom(data, entries_end_bit, stream_end_bit - entries_end_bit);
    const std::int64_t content_bits = content.BitPosition();
    const auto content_bytes = content.Take();

    const std::int64_t data_bits = env.hs - data_start_bit;
    const std::int64_t old_handle_bits = stream_end_bit - env.hs;
    std::int64_t new_handle_bits = old_handle_bits - removed_bits;
    for (const auto h : delta.add) new_handle_bits += HandleRefBits(add_code, h);
    const int type_bits = TypeCodeBits(version, code);

    BitWriter out;
    out.AlignByte();
    const std::size_t out_ms_start = out.BytePosition();
    if (!IsR2010Plus(version)) {
        const std::int64_t total = type_bits + 32 + data_bits + new_handle_bits;
        out.WriteMS(static_cast<std::uint32_t>((total + 7) / 8));
        BitWriter tw;
        tw.WriteBS(code);
        const auto tb = tw.Take();
        out.CopyBitsFrom(tb, 0, type_bits);
        out.WriteRL(static_cast<std::uint32_t>(type_bits + 32 + data_bits));
        out.CopyBitsFrom(content_bytes, 0, content_bits);
        for (int i = 0; i < (8 - (out.BitPosition() & 7)) % 8; ++i)
            out.WriteB(TargetPadsWithOne(version));
    } else {
        const std::int64_t q = type_bits + data_bits + new_handle_bits;
        const int pad = static_cast<int>((8 - (q % 8)) % 8);
        out.WriteMS(static_cast<std::uint32_t>((q + pad) / 8));
        out.WriteUMC(static_cast<std::uint32_t>(new_handle_bits + pad));
        BitWriter tw;
        tw.WriteBOT(code);
        const auto tb = tw.Take();
        out.CopyBitsFrom(tb, 0, type_bits);
        out.CopyBitsFrom(content_bytes, 0, content_bits);
        for (int i = 0; i < pad; ++i) out.WriteB(TargetPadsWithOne(version));
    }
    out.WriteCrc16DwgFrom(out_ms_start);
    return out.Take();
}

}

std::optional<std::vector<std::uint8_t>> PatchLayerControlEntries(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    const LayerControlEntryDelta& delta, std::string* why) {
    return PatchControlEntries(data, ms_start, version, kLayerControlCode,
                               "LAYER_CONTROL", 0, delta, why);
}

std::optional<std::vector<std::uint8_t>> PatchBlockControlRemoveEntries(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    const std::vector<std::uint64_t>& remove_handles, std::string* why) {
    LayerControlEntryDelta delta;
    delta.remove = remove_handles;
    return PatchControlEntries(data, ms_start, version, kBlockControlCode,
                               "BLOCK_CONTROL", 2, delta, why);
}

}
