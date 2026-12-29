#include "dwg/core/objects/entity_attr_edit.hpp"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/entity_common_section.hpp"
#include "entity_frame_patch_internal.hpp"
#include "reader/entity_reader_families.hpp"

namespace dwg::core::objects {
namespace {

struct BitEdit {
    std::int64_t start = 0;
    std::int64_t end = 0;
    std::vector<std::uint8_t> rep;
    std::int64_t rep_bits = 0;
};

struct FrameHead {
    std::size_t ms_consumed = 0;
    std::size_t umc_len = 0;
    std::uint64_t old_umc = 0;
    std::uint64_t frame_end = 0;
    std::int64_t crc_bit = 0;
};

bool ParseEntityHead(std::span<const std::uint8_t> data, std::size_t ms_start,
                     DwgVersion version, EntityCommonSection* sec, FrameHead* head,
                     std::string* reject_reason) {
    std::string why;
    if (!TryParseEntityCommonSection(data, ms_start, version, sec, &why)) {
        if (reject_reason != nullptr) *reject_reason = "公共段解不动（" + why + "）";
        return false;
    }
    head->ms_consumed = sec->ms_consumed;
    head->umc_len = sec->r2010_umc_len;
    head->old_umc = 0;
    if (IsR2010Plus(version)) {
        io::BitReader ub(data, ms_start + sec->ms_consumed);
        head->old_umc = ub.ReadUMC();
    }
    head->frame_end = static_cast<std::uint64_t>(ms_start) + head->ms_consumed + head->umc_len +
                      sec->ms_size + 2;
    if (head->frame_end > data.size()) {
        if (reject_reason != nullptr) *reject_reason = "帧界越出对象流";
        return false;
    }
    head->crc_bit = static_cast<std::int64_t>(head->frame_end - 2) * 8;
    return true;
}

std::size_t EntityTypeCodeBits(std::span<const std::uint8_t> data, std::size_t ms_start,
                               const FrameHead& head, DwgVersion version) {
    io::BitReader tb(data, ms_start);
    tb.SeekBits(static_cast<std::int64_t>(ms_start + head.ms_consumed + head.umc_len) * 8);
    if (IsR2010Plus(version)) {
        (void)tb.ReadUMC();
        (void)tb.ReadBOT();
    } else {
        (void)tb.ReadBS();
    }
    return static_cast<std::size_t>(tb.BitPosition()) -
           (ms_start + head.ms_consumed + head.umc_len) * 8;
}

std::optional<std::vector<std::uint8_t>> RebuildFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, std::int64_t crc_bit,
    std::vector<BitEdit> edits, const FrameHead& head, DwgVersion version,
    std::uint32_t old_bitsize, std::size_t type_code_bits, std::int64_t data_delta,
    std::int64_t handle_delta, std::string* reject_reason) {
    const auto fail = [reject_reason](std::string message) {
        if (reject_reason != nullptr) *reject_reason = std::move(message);
        return std::nullopt;
    };
    std::sort(edits.begin(), edits.end(), [](const BitEdit& a, const BitEdit& b) {
        return a.start < b.start;
    });
    io::BitWriter w;
    std::int64_t cursor = static_cast<std::int64_t>(ms_start) * 8;
    for (const auto& e : edits) {
        if (e.start < cursor || e.end < e.start || e.end > crc_bit) {
            return fail("补丁位窗重叠或越界");
        }
        w.CopyBitsFrom(data, cursor, e.start - cursor);
        if (e.rep_bits > 0) w.CopyBitsFrom(e.rep, 0, e.rep_bits);
        cursor = e.end;
    }
    w.CopyBitsFrom(data, cursor, crc_bit - cursor);
    if ((w.BitPosition() % 8) != 0) w.AlignByte();
    w.WriteCrc16DwgFrom(0);
    auto bytes = w.Take();
    std::string why;
    if (!PatchFrameLengthFields(bytes, head.ms_consumed, head.umc_len, version, old_bitsize,
                                type_code_bits, data_delta, handle_delta, head.old_umc,
                                &why)) {
        return fail(why.empty() ? "帧头长度字段联动失败" : why);
    }
    return bytes;
}

std::vector<std::uint8_t> TakeBits(io::BitWriter& w, std::int64_t* bits) {
    *bits = w.BitPosition();
    return w.Take();
}

struct AxisRef {
    int code = 0;
    std::uint64_t value = 0;
    std::int64_t start = 0;
    std::int64_t end = 0;
};

struct AxisWalk {
    std::vector<AxisRef> refs;
    bool closed = false;
};

AxisWalk WalkHandleAxis(std::span<const std::uint8_t> data, std::int64_t axis_start,
                        std::int64_t end_bit, bool stop_on_any_code0) {
    AxisWalk out;
    const std::int64_t total_bits = static_cast<std::int64_t>(data.size()) * 8;
    if (axis_start < 0 || axis_start >= total_bits) return out;
    if (end_bit > total_bits) end_bit = total_bits;
    io::BitReader hb(data);
    hb.SeekBits(axis_start);
    for (int i = 0; i < 8192; ++i) {
        const std::int64_t peek = hb.BitPosition();
        if (peek + 8 > end_bit) break;
        const std::uint8_t rc = hb.ReadRC();
        const std::int64_t bits = 8 + static_cast<std::int64_t>(rc & 0x0F) * 8;
        if (peek + bits > end_bit) {
            out.closed = true;
            break;
        }
        std::uint64_t val = 0;
        for (int k = 0; k < (rc & 0x0F); ++k) val = (val << 8) | hb.ReadRC();
        const int code = rc >> 4;
        if (code == 0 && (stop_on_any_code0 || val == 0)) {
            out.closed = true;
            break;
        }
        out.refs.push_back(AxisRef{code, val, peek, hb.BitPosition()});
        if (end_bit - hb.BitPosition() < 8) {
            out.closed = true;
            break;
        }
    }
    return out;
}

}

std::optional<std::vector<std::uint8_t>> PatchEntityColorFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    std::int16_t color, std::string* reject_reason) {
    const auto fail = [reject_reason](std::string message) {
        if (reject_reason != nullptr) *reject_reason = std::move(message);
        return std::nullopt;
    };
    if (color < 0 || color > 256) return fail("实体颜色索引须在 0..256 之间");
    EntityCommonSection sec;
    FrameHead head;
    if (!ParseEntityHead(data, ms_start, version, &sec, &head, reject_reason))
        return std::nullopt;
    std::int64_t cs = 0, ce = 0;
    if (version == DwgVersion::kAc1015) {
        io::BitReader br(data);
        br.SeekBits(sec.preview_end_bit);
        (void)br.ReadBB();
        (void)br.ReadBL();
        (void)br.ReadB();
        cs = br.BitPosition();
        (void)br.ReadBS();
        ce = br.BitPosition();
    } else {
        cs = sec.color_start_bit;
        ce = sec.color_end_bit;
    }
    io::BitWriter nw;
    nw.WriteBS(color);
    std::int64_t rep_bits = 0;
    auto rep = TakeBits(nw, &rep_bits);
    const std::int64_t delta = rep_bits - (ce - cs);
    std::vector<BitEdit> edits{{cs, ce, std::move(rep), rep_bits}};
    return RebuildFrame(data, ms_start, head.crc_bit, std::move(edits), head, version,
                        sec.bitsize, EntityTypeCodeBits(data, ms_start, head, version), delta,
                        0, reject_reason);
}

std::optional<std::vector<std::uint8_t>> PatchEntityLineWeightFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    std::int16_t raw, std::string* reject_reason) {
    const auto fail = [reject_reason](std::string message) {
        if (reject_reason != nullptr) *reject_reason = std::move(message);
        return std::nullopt;
    };
    if (raw < 0 || raw > 31) return fail("线宽原码须在 0..31 之间");
    EntityCommonSection sec;
    FrameHead head;
    if (!ParseEntityHead(data, ms_start, version, &sec, &head, reject_reason))
        return std::nullopt;
    const std::int64_t start = sec.common_end_bit - 8;
    const std::int64_t end = sec.common_end_bit;
    if (start < 0) return fail("公共段线宽槽不可定位");
    io::BitWriter nw;
    nw.WriteRC(static_cast<std::uint8_t>(raw));
    std::int64_t rep_bits = 0;
    auto rep = TakeBits(nw, &rep_bits);
    std::vector<BitEdit> edits{{start, end, std::move(rep), rep_bits}};
    return RebuildFrame(data, ms_start, head.crc_bit, std::move(edits), head, version,
                        sec.bitsize, EntityTypeCodeBits(data, ms_start, head, version), 0, 0,
                        reject_reason);
}

std::optional<std::vector<std::uint8_t>> PatchEntityLinetypeFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    std::uint8_t ltype_flags, std::uint64_t ltype_handle, std::string* reject_reason) {
    const auto fail = [reject_reason](std::string message) {
        if (reject_reason != nullptr) *reject_reason = std::move(message);
        return std::nullopt;
    };
    if (ltype_flags > 3) return fail("ltype_flags 越界（0..3）");
    if (ltype_flags == 3 && ltype_handle == 0) return fail("显式线型须给非零 LTYPE 句柄");
    EntityCommonSection sec;
    FrameHead head;
    if (!ParseEntityHead(data, ms_start, version, &sec, &head, reject_reason))
        return std::nullopt;
    std::int64_t flags_start = 0, flags_end = 0;
    std::uint8_t old_flags = 0;
    {
        io::BitReader br(data);
        br.SeekBits(sec.color_end_bit);
        (void)br.ReadBD();
        flags_start = br.BitPosition();
        old_flags = static_cast<std::uint8_t>(br.ReadBB());
        flags_end = br.BitPosition();
    }
    if (old_flags != sec.common.ltype_flags)
        return fail("ltype_flags 位定位与公共段解析不一致");
    const std::int64_t hs = EntityHandleStreamStartBit(data, ms_start, sec, version);
    if (hs <= 0) return fail("句柄流起点不可定位");
    std::int64_t slot_start = 0, slot_end = 0;
    try {
        io::BitReader hb(data);
        hb.SeekBits(hs);
        if (sec.common.ent_mode == 0) (void)hb.ReadHandle();
        const std::uint32_t reactors =
            sec.common.num_reactors < 10000u ? sec.common.num_reactors : 10000u;
        for (std::uint32_t i = 0; i < reactors; ++i) (void)hb.ReadHandle();
        if (!IsR2004Plus(version) || !sec.common.is_xdic_missing) (void)hb.ReadHandle();
        if (!IsR2004Plus(version) && !sec.common.no_links) {
            (void)hb.ReadHandle();
            (void)hb.ReadHandle();
        }
        (void)hb.ReadHandle();
        slot_start = hb.BitPosition();
        slot_end = slot_start;
        if (old_flags == 3) {
            (void)hb.ReadHandle();
            slot_end = hb.BitPosition();
        }
        if (slot_end > head.crc_bit) return fail("ltype 槽越过 CRC 边界（帧残缺）");
    } catch (const io::BitStreamError&) {
        return fail("句柄流走查越界（帧残缺）");
    }
    std::vector<BitEdit> edits;
    {
        io::BitWriter nw;
        nw.WriteBB(ltype_flags);
        std::int64_t bits = 0;
        auto rep = TakeBits(nw, &bits);
        edits.push_back(BitEdit{flags_start, flags_end, std::move(rep), bits});
    }
    std::int64_t handle_delta = 0;
    if (ltype_flags == 3) {
        io::BitWriter nw;
        nw.WriteHandleRef(5, ltype_handle);
        std::int64_t bits = 0;
        auto rep = TakeBits(nw, &bits);
        handle_delta = bits - (slot_end - slot_start);
        edits.push_back(BitEdit{slot_start, slot_end, std::move(rep), bits});
    } else if (old_flags == 3) {
        handle_delta = -(slot_end - slot_start);
        edits.push_back(BitEdit{slot_start, slot_end, {}, 0});
    }
    return RebuildFrame(data, ms_start, head.crc_bit, std::move(edits), head, version,
                        sec.bitsize, EntityTypeCodeBits(data, ms_start, head, version), 0,
                        handle_delta, reject_reason);
}

std::optional<std::vector<std::uint8_t>> PatchEntityStyleHandleFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    EntityStyleSlot slot, std::uint64_t new_style_handle, std::string* reject_reason) {
    const auto fail = [reject_reason](std::string message) {
        if (reject_reason != nullptr) *reject_reason = std::move(message);
        return std::nullopt;
    };
    if (new_style_handle == 0) return fail("样式句柄不得为 0");
    EntityCommonSection sec;
    FrameHead head;
    if (!ParseEntityHead(data, ms_start, version, &sec, &head, reject_reason))
        return std::nullopt;
    const std::int64_t hs = EntityHandleStreamStartBit(data, ms_start, sec, version);
    if (hs <= 0) return fail("句柄流起点不可定位");
    std::int64_t after_common = 0;
    EntityHandle ltype_dummy = 0;
    (void)families::ReadEntityLayerHandle(data, hs, version, sec.common, sec.own.value, &after_common,
                                &ltype_dummy);
    if (after_common <= 0 || after_common >= head.crc_bit)
        return fail("公共句柄流槽组不可定位");
    std::int64_t slot_start = 0, slot_end = 0;
    try {
        if (slot == EntityStyleSlot::kTextStyle || slot == EntityStyleSlot::kDimStyle) {
            io::BitReader hb(data);
            hb.SeekBits(after_common);
            slot_start = hb.BitPosition();
            (void)hb.ReadHandle();
            slot_end = hb.BitPosition();
        } else {
            const bool thick = IsR2010Plus(version);
            const AxisWalk walk = WalkHandleAxis(data, after_common, head.crc_bit, thick);
            if (!walk.closed) return fail("TABLE 类型轴未闭合（宁拒不猜）");
            if (thick) {
                if (walk.refs.empty() || walk.refs.back().code != 5)
                    return fail("TABLE 厚形样式槽不可定位（末枚非 code-5）");
                slot_start = walk.refs.back().start;
                slot_end = walk.refs.back().end;
            } else {
                if (walk.refs.size() < 2)
                    return fail("TABLE 薄形样式槽不可定位（轴不足 2 枚）");
                slot_start = walk.refs[1].start;
                slot_end = walk.refs[1].end;
            }
        }
        if (slot_end > head.crc_bit) return fail("样式槽越过 CRC 边界（帧残缺）");
    } catch (const io::BitStreamError&) {
        return fail("句柄流走查越界（帧残缺）");
    }
    io::BitWriter nw;
    nw.WriteHandleRef(5, new_style_handle);
    std::int64_t rep_bits = 0;
    auto rep = TakeBits(nw, &rep_bits);
    const std::int64_t delta = rep_bits - (slot_end - slot_start);
    std::vector<BitEdit> edits{{slot_start, slot_end, std::move(rep), rep_bits}};
    return RebuildFrame(data, ms_start, head.crc_bit, std::move(edits), head, version,
                        sec.bitsize, EntityTypeCodeBits(data, ms_start, head, version), 0,
                        delta, reject_reason);
}

std::optional<std::vector<std::uint8_t>> PatchLayerRecordFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    const LayerRecordPatch& patch, std::string* reject_reason) {
    const auto fail = [reject_reason](std::string message) {
        if (reject_reason != nullptr) *reject_reason = std::move(message);
        return std::nullopt;
    };
    if (patch.has_color && (patch.color < 1 || patch.color > 255))
        return fail("图层颜色索引须在 1..255 之间");
    if (patch.has_ltype && patch.ltype_handle == 0)
        return fail("图层线型句柄不得为 0");
    std::size_t ms_consumed = 0;
    std::uint32_t ms_size = 0;
    if (!TryReadMs(data, ms_start, ms_consumed, ms_size) || ms_size == 0)
        return fail("帧 MS 字段不可读");
    std::size_t umc_len = 0;
    std::uint64_t umc_value = 0;
    if (IsR2010Plus(version)) {
        io::BitReader ub(data, ms_start + ms_consumed);
        umc_value = ub.ReadUMC();
        umc_len = ub.BytePosition() - (ms_start + ms_consumed);
    }
    const std::uint64_t frame_end =
        static_cast<std::uint64_t>(ms_start) + ms_consumed + umc_len + ms_size + 2;
    if (frame_end > data.size()) return fail("帧界越出对象流");
    const std::int64_t crc_bit = static_cast<std::int64_t>(frame_end - 2) * 8;
    io::BitReader br(data);
    br.SeekBits(static_cast<std::int64_t>(ms_start + ms_consumed) * 8);
    try {
        std::uint32_t bitsize = 0;
        std::size_t obj_start = ms_start + ms_consumed;
        if (IsR2010Plus(version)) {
            umc_value = br.ReadUMC();
            (void)br.ReadBOT();
            obj_start = ms_start + ms_consumed + umc_len;
            const std::uint64_t declared_bits =
                (frame_end - 2) > obj_start ? ((frame_end - 2) - obj_start) * 8 : 0;
            const std::uint64_t bits =
                umc_value <= declared_bits ? declared_bits - umc_value : 0;
            bitsize = static_cast<std::uint32_t>(bits < declared_bits ? bits : declared_bits);
        } else {
            (void)br.ReadBS();
            bitsize = static_cast<std::uint32_t>(br.ReadRL());
        }
        const std::int64_t hs =
            static_cast<std::int64_t>(obj_start) * 8 + static_cast<std::int64_t>(bitsize);
        (void)br.ReadHandle();
        if (!families::SkipEed(br)) return fail("EED 链解不动");
        const std::int64_t num_reactors = br.ReadBL();
        if (num_reactors < 0 || num_reactors > 100'000) return fail("reactors 计数越界");
        bool xdic_missing = false;
        if (version != DwgVersion::kAc1015) xdic_missing = br.ReadB();
        if (version == DwgVersion::kAc1027 || version == DwgVersion::kAc1032) (void)br.ReadB();
        if (IsR2007Plus(version)) {
            io::BitReader sub(data, 0);
            if (!families::LocateStringArea(data, obj_start, bitsize, &sub))
                return fail("R2007+ 串区定位失败（宁拒不猜）");
            sub.SetStringMode(io::StringMode::kTu);
            br.AttachStringStream(&sub);
            (void)br.ReadTV();
            br.DetachStringStream();
        } else {
            (void)br.ReadTV();
        }
        if (IsR2007Plus(version)) {
            (void)br.ReadBS();
        } else {
            (void)br.ReadB();
            (void)br.ReadBS();
            (void)br.ReadB();
        }
        const std::int64_t flag0_start = br.BitPosition();
        const std::uint16_t flag0 = static_cast<std::uint16_t>(br.ReadBS());
        const std::int64_t flag0_end = br.BitPosition();
        std::vector<BitEdit> edits;
        if (patch.has_color) {
            if (version == DwgVersion::kAc1015) {
                const std::int64_t cs = br.BitPosition();
                (void)br.ReadBS();
                const std::int64_t ce = br.BitPosition();
                io::BitWriter nw;
                nw.WriteBS(patch.color);
                std::int64_t bits = 0;
                auto rep = TakeBits(nw, &bits);
                edits.push_back(BitEdit{cs, ce, std::move(rep), bits});
            } else {
                const std::int64_t idx_s = br.BitPosition();
                (void)br.ReadBS();
                const std::int64_t idx_e = br.BitPosition();
                const std::int64_t rgb_s = br.BitPosition();
                (void)br.ReadBL();
                const std::int64_t rgb_e = br.BitPosition();
                const std::uint8_t flag = static_cast<std::uint8_t>(br.ReadRC());
                if (flag < 4) {
                    if ((flag & 1) != 0) (void)br.ReadTV();
                    if ((flag & 2) != 0) (void)br.ReadTV();
                }
                {
                    io::BitWriter nw;
                    nw.WriteBS(0);
                    std::int64_t bits = 0;
                    auto rep = TakeBits(nw, &bits);
                    edits.push_back(BitEdit{idx_s, idx_e, std::move(rep), bits});
                }
                {
                    io::BitWriter nw;
                    nw.WriteBL(0xC3000000u | static_cast<std::uint32_t>(patch.color));
                    std::int64_t bits = 0;
                    auto rep = TakeBits(nw, &bits);
                    edits.push_back(BitEdit{rgb_s, rgb_e, std::move(rep), bits});
                }
            }
        }
        if (patch.has_on || patch.has_frozen || patch.has_locked) {
            std::uint16_t nf = flag0;
            if (patch.has_frozen) nf = patch.frozen ? (nf | 0x1) : (nf & ~0x1u);
            if (patch.has_on) nf = patch.on ? (nf & ~0x2u) : (nf | 0x2);
            if (patch.has_locked) nf = patch.locked ? (nf | 0x8) : (nf & ~0x8u);
            if (nf != flag0) {
                io::BitWriter nw;
                nw.WriteBS(static_cast<std::int16_t>(nf));
                std::int64_t bits = 0;
                auto rep = TakeBits(nw, &bits);
                edits.push_back(BitEdit{flag0_start, flag0_end, std::move(rep), bits});
            }
        }
        if (patch.has_ltype) {
            const bool is_r2013 =
                version == DwgVersion::kAc1027 || version == DwgVersion::kAc1032;
            const int tail = IsR2007Plus(version) ? (is_r2013 ? 5 : 4) : 3;
            const int ltype_idx = IsR2007Plus(version) ? (is_r2013 ? 3 : tail - 1) : 2;
            const bool has_xdic = version == DwgVersion::kAc1015 || !xdic_missing;
            io::BitReader hb(data);
            hb.SeekBits(hs);
            (void)hb.ReadHandle();
            for (std::int64_t i = 0; i < num_reactors; ++i) (void)hb.ReadHandle();
            if (has_xdic) (void)hb.ReadHandle();
            std::int64_t ls = -1, le = -1;
            for (int i = 0; i < tail; ++i) {
                const std::int64_t s = hb.BitPosition();
                (void)hb.ReadHandle();
                const std::int64_t e = hb.BitPosition();
                if (i == ltype_idx) {
                    ls = s;
                    le = e;
                }
            }
            if (ls < 0 || le > crc_bit) return fail("LAYER ltype 槽不可定位");
            io::BitWriter nw;
            nw.WriteHandleRef(5, patch.ltype_handle);
            std::int64_t bits = 0;
            auto rep = TakeBits(nw, &bits);
            edits.push_back(BitEdit{ls, le, std::move(rep), bits});
        }
        if (edits.empty()) {
            return std::vector<std::uint8_t>(
                data.begin() + static_cast<std::ptrdiff_t>(ms_start),
                data.begin() + static_cast<std::ptrdiff_t>(frame_end));
        }
        std::int64_t data_delta = 0;
        std::int64_t handle_delta = 0;
        for (const auto& e : edits) {
            const std::int64_t d = e.rep_bits - (e.end - e.start);
            if (e.end <= hs) {
                data_delta += d;
            } else {
                handle_delta += d;
            }
        }
        std::size_t type_code_bits = 0;
        {
            io::BitReader tb(data);
            tb.SeekBits(static_cast<std::int64_t>(ms_start + ms_consumed) * 8);
            if (IsR2010Plus(version)) {
                (void)tb.ReadUMC();
                (void)tb.ReadBOT();
            } else {
                (void)tb.ReadBS();
            }
            type_code_bits =
                static_cast<std::size_t>(tb.BitPosition()) - (ms_start + ms_consumed) * 8;
        }
        FrameHead head;
        head.ms_consumed = ms_consumed;
        head.umc_len = umc_len;
        head.old_umc = umc_value;
        head.frame_end = frame_end;
        head.crc_bit = crc_bit;
        return RebuildFrame(data, ms_start, crc_bit, std::move(edits), head, version, bitsize,
                            type_code_bits, data_delta, handle_delta, reject_reason);
    } catch (const io::BitStreamError&) {
        return fail("记录走查越界（帧残缺）");
    }
}

}
