#include "named_object_reencoder_internal.hpp"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/format/class_table.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/model/entities/symbol_tables.hpp"

#include "entity_frame_reencoder_ops.hpp"
#include "dwg/core/objects/frame_tail_pad.hpp"

namespace dwg::core::objects {
namespace named_object_detail {

bool TryReadEnvelope(std::span<const std::uint8_t> data, std::size_t ms_start,
                     DwgVersion source, const format::ClassTable* classes, FrameEnvelope* out,
                     std::string* why) {
    const auto fail = [why](const char* reason) {
        if (why != nullptr) *why = reason;
        return false;
    };
    std::size_t ms_consumed = 0;
    std::uint32_t ms_size = 0;
    if (!TryReadMs(data, ms_start, ms_consumed, ms_size) || ms_size == 0)
        return fail("MS 字段不可读");
    const std::size_t type_byte = ms_start + ms_consumed;
    if (type_byte >= data.size()) return fail("类型码越出对象流");
    try {
        std::size_t umc_len = 0;
        if (IsR2010Plus(source)) {
            io::BitReader ub(data, type_byte);
            (void)ub.ReadUMC();
            umc_len = ub.BytePosition() - type_byte;
        }
        const std::int64_t frame_end = static_cast<std::int64_t>(ms_start) +
                                       static_cast<std::int64_t>(ms_consumed) +
                                       static_cast<std::int64_t>(umc_len) +
                                       static_cast<std::int64_t>(ms_size) + 2;
        if (frame_end > static_cast<std::int64_t>(data.size()) || frame_end <= 2)
            return fail("帧界越出对象流");
        io::BitReader br(data, type_byte);
        std::int16_t raw = 0;
        std::int64_t hs = 0;
        if (IsR2010Plus(source)) {

            const std::int64_t handle_stream_bits = static_cast<std::int64_t>(br.ReadUMC());
            const std::int64_t obj_start_bit = br.BitPosition();
            raw = br.ReadBOT();
            const std::int64_t declared_bits = (frame_end - 2 - obj_start_bit / 8) * 8;
            const std::int64_t bits = declared_bits - handle_stream_bits;
            hs = obj_start_bit + std::max<std::int64_t>(0, bits);
        } else {
            raw = br.ReadBS();
            hs = type_byte * 8 + static_cast<std::int64_t>(br.ReadRL());
        }
        if (hs <= br.BitPosition() || hs > (frame_end - 2) * 8) return fail("句柄流起点越界");
        *out = FrameEnvelope{};
        out->ms_start = ms_start;
        out->ms_consumed = ms_consumed;
        out->ms_size = ms_size;
        out->raw_type_code = raw;
        const bool class_routed =
            classes != nullptr && raw >= 500 && !classes->NameOf(raw).empty();
        out->canonical_type_code = class_routed ? classes->Normalize(raw) : raw;
        out->body_bit = br.BitPosition();
        out->hs = hs;
        out->frame_end = frame_end;
    } catch (const io::BitStreamError& ex) {
        return fail(ex.what());
    }
    if (why != nullptr) why->clear();
    return true;
}

std::vector<std::uint8_t> AssembleFrame(io::BitWriter& body, std::int64_t hs_local,
                                        DwgVersion target) {

    AlignByTargetPad(body, target);
    auto body_bytes = body.Take();
    io::BitWriter out;
    out.WriteMS(static_cast<std::uint32_t>(body_bytes.size()));
    const std::size_t ms_len = out.BytePosition();
    if (IsR2010Plus(target)) {
        const std::int64_t body_bits = static_cast<std::int64_t>(body_bytes.size()) * 8;
        out.WriteUMC(static_cast<std::uint64_t>(std::max<std::int64_t>(0, body_bits - hs_local)));
    }
    out.WriteRawBytes(body_bytes);
    out.AlignByte();
    auto full = out.Take();
    if (!IsR2010Plus(target)) {

        std::size_t type_bits = 0;
        {
            io::BitReader tr(full, ms_len);
            tr.SeekBits(static_cast<std::int64_t>(ms_len) * 8);
            (void)tr.ReadBS();
            type_bits = static_cast<std::size_t>(tr.BitPosition()) - ms_len * 8;
        }
        PatchRlBits(full, ms_len * 8 + type_bits, static_cast<std::uint32_t>(hs_local));
    }
    io::BitWriter fin(std::move(full));
    fin.WriteCrc16DwgFrom(0);
    return fin.Take();
}

void BeginBody(io::BitWriter& body, std::int16_t raw_type, DwgVersion target) {
    if (IsR2010Plus(target)) {
        body.WriteBOT(raw_type);
    } else {
        body.WriteBS(raw_type);
        body.WriteRL(0);
    }
}

NamedObjectFrame IdentityFrame(std::span<const std::uint8_t> data, const FrameEnvelope& env,
                               std::int16_t raw, std::int16_t canon, std::uint64_t own) {
    NamedObjectFrame out;
    out.status = NamedObjectStatus::kReencoded;
    const std::size_t end = std::min<std::size_t>(env.frame_end, data.size());
    const std::size_t start = std::min(env.ms_start, end);
    out.bytes.assign(data.begin() + static_cast<std::ptrdiff_t>(start),
                     data.begin() + static_cast<std::ptrdiff_t>(end));
    out.raw_type_code = raw;
    out.canonical_type_code = canon;
    out.own_handle = own;
    return out;
}

NamedObjectFrame Refuse(std::int16_t raw, std::int16_t canon, const ObjectHead& head,
                        std::string why) {
    NamedObjectFrame out;
    out.status = NamedObjectStatus::kRefused;
    out.raw_type_code = raw;
    out.canonical_type_code = canon;
    out.own_handle = head.own.value;
    out.why = std::move(why);
    return out;
}

bool ReadHandleStreamHead(io::BitReader& hb, DwgVersion source, const ObjectHead& head,
                          HandleStreamHead* out) {
    out->owner = hb.ReadHandle();
    out->reactors.clear();
    for (std::int32_t i = 0; i < head.num_reactors; ++i) out->reactors.push_back(hb.ReadHandle());
    out->has_xdic_slot = !IsR2004Plus(source) || !head.is_xdic_missing;
    if (out->has_xdic_slot) out->xdic = hb.ReadHandle();
    return true;
}

void WriteHandleStreamHead(io::BitWriter& body, const HandleStreamHead& head,
                           const ObjectHead& object_head, const format::TargetShape& dst) {
    body.WriteHandleRef(head.owner.code, head.owner.value);
    for (const auto& r : head.reactors) body.WriteHandleRef(r.code, r.value);
    const bool dst_has_xdic = !dst.r2004_plus || !object_head.is_xdic_missing;
    if (dst_has_xdic) {
        if (head.has_xdic_slot) {
            body.WriteHandleRef(head.xdic.code, head.xdic.value);
        } else {

            body.WriteHandleRef(3, 0);
        }
    }
}

bool TryLocateStringAreaStart(std::span<const std::uint8_t> data, std::int64_t hs,
                              std::int64_t body_start_bit, std::int64_t* out_start,
                              std::string* why) {
    const auto fail = [why](const char* reason) {
        if (why != nullptr) *why = reason;
        return false;
    };
    *out_start = hs;
    if (hs < 34 || hs > static_cast<std::int64_t>(data.size()) * 8) return fail("句柄流起点越界");
    try {
        io::BitReader br(data);
        br.SeekBits(hs - 1);
        if (!br.ReadB()) return true;
        br.SeekBits(hs - 17);
        std::uint32_t size = br.ReadRS();
        std::int64_t field_bits = 17;
        if ((size & 0x8000) != 0) {
            br.SeekBits(hs - 33);
            size = (size & 0x7FFF) | (static_cast<std::uint32_t>(br.ReadRS()) << 15);
            field_bits = 33;
        }
        const std::int64_t start = hs - field_bits - static_cast<std::int64_t>(size);
        if (start < body_start_bit || start >= hs)
            return fail("串区位长与句柄流起点不自洽");
        *out_start = start;
    } catch (const io::BitStreamError& ex) {
        return fail(ex.what());
    }
    return true;
}

namespace {

struct VersionSplice {
    std::int64_t pos = 0;
    std::int32_t bits = 0;
    bool insert = false;
};

bool R2013PlusVersion(DwgVersion v) noexcept {
    return static_cast<std::uint16_t>(v) >= static_cast<std::uint16_t>(DwgVersion::kAc1027);
}

bool ResolveVersionSplice(std::int16_t code, DwgVersion source, DwgVersion target,
                          std::span<const std::uint8_t> data, const ObjectHead& head,
                          std::int64_t area_start, VersionSplice* out, std::string* why) {
    const bool src2013 = R2013PlusVersion(source);
    const bool dst2013 = R2013PlusVersion(target);
    const bool src2018 = source == DwgVersion::kAc1032;
    const bool dst2018 = target == DwgVersion::kAc1032;
    *out = VersionSplice{};

    if (code == kMLineStyleRecordTypeCode && src2018 != dst2018) {
        if (why != nullptr)
            *why = "MLINESTYLE 跨 AC1032 界需 lt_index 迁句柄流（另票）";
        return false;
    }

    if (code == kTypeMLeaderStyle && src2013 != dst2013) {
        out->pos = area_start;
        out->bits = 1;
        out->insert = dst2013;
        return true;
    }

    if ((code == kTypeSectionViewStyle || code == kTypeDetailViewStyle) && src2018 != dst2018) {
        try {
            io::BitReader br(data);
            br.SeekBits(head.body_start_bit);
            (void)br.ReadBS();
            out->pos = br.BitPosition();
        } catch (const io::BitStreamError& ex) {
            if (why != nullptr) *why = std::string("510/511 头字段走查失败（") + ex.what() + "）";
            return false;
        }
        out->bits = 32;
        out->insert = dst2018;
        return true;
    }
    return true;
}

}

NamedObjectFrame CarryR2010Frame(std::span<const std::uint8_t> data, const FrameEnvelope& env,
                                 DwgVersion source, const format::TargetShape& dst) {
    ObjectHead head;
    std::string why;
    if (!TryParseObjectHead(data, env.body_bit, source, &head, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "公共头解不动（" + why + "）");

    std::int64_t area_start = env.hs;
    if (!TryLocateStringAreaStart(data, env.hs, head.body_start_bit, &area_start, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "集中串区解不动（" + why + "）");

    VersionSplice splice;
    if (!ResolveVersionSplice(env.canonical_type_code, source, dst.version, data, head, area_start,
                              &splice, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "R2010+ 同形对但该族有未定谱的版本增删（" + why + "）");

    HandleStreamHead hs_head;
    std::vector<io::HandleReference> rest;
    std::int64_t hs_src_end = env.hs;
    try {
        io::BitReader hb(data);
        hb.SeekBits(env.hs);
        ReadHandleStreamHead(hb, source, head, &hs_head);
        ReadHandleStreamRest(hb, (env.frame_end - 2) * 8, &rest, &hs_src_end);
    } catch (const io::BitStreamError& ex) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      std::string("句柄流解不动（") + ex.what() + "）");
    }

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);

    if (splice.bits == 0) {
        body.CopyBitsFrom(data, head.body_start_bit, env.hs - head.body_start_bit);
    } else if (splice.insert) {
        body.CopyBitsFrom(data, head.body_start_bit, splice.pos - head.body_start_bit);
        for (std::int32_t i = 0; i < splice.bits; ++i) body.WriteB(false);
        body.CopyBitsFrom(data, splice.pos, env.hs - splice.pos);
    } else {
        body.CopyBitsFrom(data, head.body_start_bit, splice.pos - head.body_start_bit);
        body.CopyBitsFrom(data, splice.pos + splice.bits,
                          env.hs - splice.pos - splice.bits);
    }
    const std::int64_t hs_local = body.BitPosition();
    WriteHandleStreamHead(body, hs_head, head, dst);
    for (const auto& r : rest) body.WriteHandleRef(r.code, r.value);
    CopyTailPadding(body, data, hs_src_end, env, source == dst.version);

    NamedObjectFrame out;
    out.status = NamedObjectStatus::kReencoded;
    out.bytes = AssembleFrame(body, hs_local, dst.version);
    out.raw_type_code = env.raw_type_code;
    out.canonical_type_code = env.canonical_type_code;
    out.own_handle = head.own.value;
    return out;
}

void CopyTailPadding(io::BitWriter& body, std::span<const std::uint8_t> data,
                      std::int64_t from_bit, const FrameEnvelope& env, bool same_version) {
    const std::int64_t crc_bit = (env.frame_end - 2) * 8;
    std::int64_t count = crc_bit - from_bit;
    if (count <= 0) return;
    if (!same_version) count = (count / 8) * 8;
    if (count > 0) body.CopyBitsFrom(data, from_bit, count);
}

bool ReadHandleStreamRest(io::BitReader& hb, std::int64_t crc_bit,
                          std::vector<io::HandleReference>* out, std::int64_t* end_bit) {
    out->clear();
    while (hb.BitPosition() + 8 <= crc_bit) {
        const std::int64_t pos = hb.BitPosition();
        io::HandleReference ref;
        try {
            ref = hb.ReadHandle();
        } catch (const io::BitStreamError&) {
            hb.SeekBits(pos);
            break;
        }
        const std::int64_t remaining = crc_bit - hb.BitPosition();
        if (remaining < 16) {
            hb.SeekBits(pos);
            break;
        }
        out->push_back(ref);
        if (remaining <= 23) break;
    }
    *end_bit = hb.BitPosition();
    return true;
}

}
}
