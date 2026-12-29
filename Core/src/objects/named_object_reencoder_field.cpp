#include "named_object_reencoder_internal.hpp"

#include <string>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"

namespace dwg::core::objects {
namespace named_object_detail {

NamedObjectFrame ReencodeFieldFrame(std::span<const std::uint8_t> data,
                                    const FrameEnvelope& env, DwgVersion source,
                                    const format::TargetShape& dst) {
    ObjectHead head;
    std::string why;
    if (!TryParseObjectHead(data, env.body_bit, source, &head, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "公共头解不动（" + why + "）");
    if (source == dst.version)
        return IdentityFrame(data, env, env.raw_type_code, env.canonical_type_code,
                             head.own.value);
    if (IsR2007Plus(source) || dst.r2007_plus)
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "R2007+ 集中串区/TU 字段（本刀只覆盖 AC1015↔AC1018）");
    if (!((source == DwgVersion::kAc1015 && dst.version == DwgVersion::kAc1018) ||
          (source == DwgVersion::kAc1018 && dst.version == DwgVersion::kAc1015)))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "FIELD 跨档射程外（只覆盖 AC1015↔AC1018）");

    try {
        io::BitReader sub(data);
        sub.SeekBits(head.body_start_bit);
        (void)sub.ReadTV();
        (void)sub.ReadTV();
        const std::int64_t num_childs = sub.ReadBL();
        const std::int64_t num_objects = sub.ReadBL();
        (void)sub.ReadTV();
        if (num_childs < 0 || num_childs > 20000 || num_objects < 0 || num_objects > 20000)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "FIELD 子字段/对象计数越界");
        if (sub.BitPosition() > env.hs)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "FIELD 数据区前缀越过句柄流起点");
    } catch (const io::BitStreamError& ex) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      std::string("FIELD 数据区前缀解不动（") + ex.what() + "）");
    }

    HandleStreamHead hs_head;
    std::vector<io::HandleReference> rest;
    std::int64_t src_end = env.hs;
    try {
        io::BitReader hb(data);
        hb.SeekBits(env.hs);
        ReadHandleStreamHead(hb, source, head, &hs_head);
        if (source == DwgVersion::kAc1015 && hs_head.has_xdic_slot &&
            hs_head.xdic.value == 0)
            head.is_xdic_missing = true;
        const std::int64_t crc_bit = (env.frame_end - 2) * 8;
        while (crc_bit - hb.BitPosition() >= 8) {
            const std::int64_t pos = hb.BitPosition();
            try {
                rest.push_back(hb.ReadHandle());
            } catch (const io::BitStreamError&) {
                hb.SeekBits(pos);
                break;
            }
        }
        src_end = hb.BitPosition();
        if (src_end > crc_bit || crc_bit - src_end > 7)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "FIELD 句柄流尾垫不闭合");
    } catch (const io::BitStreamError& ex) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      std::string("FIELD 句柄流解不动（") + ex.what() + "）");
    }

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);
    body.CopyBitsFrom(data, head.body_start_bit, env.hs - head.body_start_bit);
    const std::int64_t hs_local = body.BitPosition();
    WriteHandleStreamHead(body, hs_head, head, dst);
    for (const auto& ref : rest) body.WriteHandleRef(ref.code, ref.value);
    CopyTailPadding(body, data, src_end, env, false);

    NamedObjectFrame out;
    out.status = NamedObjectStatus::kReencoded;
    out.bytes = AssembleFrame(body, hs_local, dst.version);
    out.raw_type_code = env.raw_type_code;
    out.canonical_type_code = env.canonical_type_code;
    out.own_handle = head.own.value;
    return out;
}

NamedObjectFrame ReencodeFieldListFrame(std::span<const std::uint8_t> data,
                                        const FrameEnvelope& env, DwgVersion source,
                                        const format::TargetShape& dst) {
    ObjectHead head;
    std::string why;
    if (!TryParseObjectHead(data, env.body_bit, source, &head, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "FIELDLIST 公共头解不动（" + why + "）");
    if (source == dst.version)
        return IdentityFrame(data, env, env.raw_type_code, env.canonical_type_code,
                             head.own.value);

    std::int32_t num_fields = -1;
    bool unknown = false;
    bool has_strings = false;
    try {
        io::BitReader sub(data);
        sub.SeekBits(head.body_start_bit);
        num_fields = sub.ReadBL();
        if (num_fields < 0 || num_fields > 20000)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "FIELDLIST num_fields 越界");
        unknown = sub.ReadB() != 0;
        if (IsR2007Plus(source)) has_strings = sub.ReadB() != 0;
        if (has_strings)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "FIELDLIST 带集中串区（本件未建模，宁拒不猜）");
        if (sub.BitPosition() != env.hs)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "FIELDLIST 数据区停点不闭合（末位未落句柄流起点）");
    } catch (const io::BitStreamError& ex) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      std::string("FIELDLIST 数据区解不动（") + ex.what() + "）");
    }

    HandleStreamHead hs_head;
    std::vector<io::HandleReference> field_refs;
    std::int64_t src_end = env.hs;
    try {
        io::BitReader hb(data);
        hb.SeekBits(env.hs);
        if (!ReadHandleStreamHead(hb, source, head, &hs_head))
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "FIELDLIST 句柄流公共段解不动");
        field_refs.reserve(static_cast<std::size_t>(num_fields));
        for (std::int32_t i = 0; i < num_fields; ++i) field_refs.push_back(hb.ReadHandle());
        src_end = hb.BitPosition();
        const std::int64_t crc_bit = (env.frame_end - 2) * 8;
        if (src_end > crc_bit || crc_bit - src_end > 7)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "FIELDLIST 句柄流尾垫不闭合");
    } catch (const io::BitStreamError& ex) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      std::string("FIELDLIST 句柄流解不动（") + ex.what() + "）");
    }

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);
    body.WriteBL(num_fields);
    body.WriteB(unknown);
    if (dst.r2007_plus) body.WriteB(has_strings);
    const std::int64_t hs_local = body.BitPosition();
    WriteHandleStreamHead(body, hs_head, head, dst);
    for (const auto& ref : field_refs) body.WriteHandleRef(ref.code, ref.value);
    CopyTailPadding(body, data, src_end, env, false);

    NamedObjectFrame out;
    out.status = NamedObjectStatus::kReencoded;
    out.bytes = AssembleFrame(body, hs_local, dst.version);
    out.raw_type_code = env.raw_type_code;
    out.canonical_type_code = env.canonical_type_code;
    out.own_handle = head.own.value;
    return out;
}

NamedObjectFrame ReencodeImageDefFrame(std::span<const std::uint8_t> data,
                                       const FrameEnvelope& env, DwgVersion source,
                                       const format::TargetShape& dst) {

    if (IsR2010Plus(source) && !dst.r2007_plus) {
        ObjectHead head;
        std::string why;
        if (!TryParseObjectHead(data, env.body_bit, source, &head, &why))
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "IMAGEDEF 公共头解不动（" + why + "）");
        return ReencodeImageDefToPre2007(data, env, source, dst, head);
    }
    if (!(IsR2010Plus(source) && dst.r2010_plus) &&
        !(!IsR2007Plus(source) && dst.r2007_plus))
        return NamedObjectFrame{};
    ObjectHead head;
    std::string why;
    if (!TryParseObjectHead(data, env.body_bit, source, &head, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "IMAGEDEF 公共头解不动（" + why + "）");
    if (!IsR2007Plus(source) && dst.r2007_plus)
        return ReencodeImageDefCrossR2007(data, env, source, dst, head);
    if (source == dst.version)
        return IdentityFrame(data, env, env.raw_type_code, env.canonical_type_code,
                             head.own.value);
    const std::int64_t crc_bit = (env.frame_end - 2) * 8;
    if (env.hs <= head.body_start_bit || env.hs > crc_bit)
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "IMAGEDEF 帧界/句柄流起点不闭合");

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);
    body.CopyBitsFrom(data, head.body_start_bit, env.hs - head.body_start_bit);
    const std::int64_t hs_local = body.BitPosition();
    body.CopyBitsFrom(data, env.hs, crc_bit - env.hs);

    NamedObjectFrame out;
    out.status = NamedObjectStatus::kReencoded;
    out.bytes = AssembleFrame(body, hs_local, dst.version);
    out.raw_type_code = env.raw_type_code;
    out.canonical_type_code = env.canonical_type_code;
    out.own_handle = head.own.value;
    return out;
}

NamedObjectFrame ReencodeProxyObjectFrame(std::span<const std::uint8_t> data,
                                          const FrameEnvelope& env, DwgVersion source,
                                          const format::TargetShape& dst) {
    if (!(IsR2010Plus(source) && dst.r2010_plus)) return NamedObjectFrame{};
    ObjectHead head;
    std::string why;
    if (!TryParseObjectHead(data, env.body_bit, source, &head, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "ACAD_PROXY_OBJECT 公共头解不动（" + why + "）");
    if (source == dst.version)
        return IdentityFrame(data, env, env.raw_type_code, env.canonical_type_code,
                             head.own.value);
    const std::int64_t crc_bit = (env.frame_end - 2) * 8;
    if (head.body_start_bit < 0 || env.hs <= head.body_start_bit || env.hs > crc_bit)
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "ACAD_PROXY_OBJECT 帧界/句柄流起点不闭合");

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);
    const std::int64_t hs_local =
        body.BitPosition() + (env.hs - head.body_start_bit);
    body.CopyBitsFrom(data, head.body_start_bit, crc_bit - head.body_start_bit);

    NamedObjectFrame out;
    out.status = NamedObjectStatus::kReencoded;
    out.bytes = AssembleFrame(body, hs_local, dst.version);
    out.raw_type_code = env.raw_type_code;
    out.canonical_type_code = env.canonical_type_code;
    out.own_handle = head.own.value;
    return out;
}

NamedObjectFrame ReencodeR2000ObjectRecordFrame(std::span<const std::uint8_t> data,
                                                const FrameEnvelope& env, DwgVersion source,
                                                const format::TargetShape& dst,
                                                std::int16_t canonical_type) {
    if (!(source == DwgVersion::kAc1018 && dst.version == DwgVersion::kAc1015))
        return NamedObjectFrame{};
    ObjectHead head;
    std::string why;
    if (!TryParseObjectHead(data, env.body_bit, source, &head, &why))
        return Refuse(env.raw_type_code, canonical_type, head,
                      "R2000 对象记录公共头解不动（" + why + "）");
    HandleStreamHead hs_head;
    std::vector<io::HandleReference> rest;
    std::int64_t src_end = env.hs;
    try {
        io::BitReader hb(data);
        hb.SeekBits(env.hs);
        if (!ReadHandleStreamHead(hb, source, head, &hs_head))
            return Refuse(env.raw_type_code, canonical_type, head,
                          "R2000 对象记录句柄流公共段解不动");
        if (!ReadHandleStreamRest(hb, static_cast<std::int64_t>(env.frame_end - 2) * 8, &rest,
                                  &src_end))
            return Refuse(env.raw_type_code, canonical_type, head,
                          "R2000 对象记录句柄流尾段解不动");
    } catch (const io::BitStreamError& ex) {
        return Refuse(env.raw_type_code, canonical_type, head,
                      std::string("R2000 对象记录句柄流解不动（") + ex.what() + "）");
    }

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);
    body.CopyBitsFrom(data, head.body_start_bit, env.hs - head.body_start_bit);
    const std::int64_t hs_local = body.BitPosition();
    WriteHandleStreamHead(body, hs_head, head, dst);
    for (const auto& r : rest) body.WriteHandleRef(r.code, r.value);

    if (dst.version == DwgVersion::kAc1015) {
        const int pad = static_cast<int>((8 - (body.BitPosition() & 7)) & 7);
        for (int i = 0; i < pad; ++i) body.WriteB(true);
    } else {
        CopyTailPadding(body, data, src_end, env, false);
    }

    NamedObjectFrame out;
    out.status = NamedObjectStatus::kReencoded;
    out.bytes = AssembleFrame(body, hs_local, dst.version);
    out.raw_type_code = env.raw_type_code;
    out.canonical_type_code = canonical_type;
    out.own_handle = head.own.value;
    return out;
}

}
}
