#include "named_object_reencoder_internal.hpp"

#include <cstdint>
#include <string>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"

namespace dwg::core::objects {
namespace named_object_detail {

namespace {

constexpr std::int32_t kMaxVsReactors = 8;
constexpr std::int32_t kMaxHatchAngles = 1024;

struct VsWalk {
    std::vector<CmcSlot> colors;
    std::int64_t tail_start = 0;
    bool tail_present = false;
};

CmcSlot ReadVsColor(io::BitReader& br, DwgVersion source) {
    CmcSlot c;
    c.start_bit = br.BitPosition();
    c.index = br.ReadBS();
    if (IsR2004Plus(source)) {
        c.rgb = static_cast<std::uint32_t>(br.ReadBL());
        c.flag = br.ReadRC();
        if (c.flag != 0)
            throw io::BitStreamError("视图样式 CMC flag≠0（色名/色簿串本族无槽位）");
    }
    c.end_bit = br.BitPosition();
    return c;
}

void TakeVsColor(io::BitReader& br, DwgVersion source, VsWalk* w) {
    w->colors.push_back(ReadVsColor(br, source));
}

void WalkSectionTail(io::BitReader& br, VsWalk* w) {
    (void)br.ReadBD();
    (void)br.ReadBL();
    (void)br.ReadB();
    (void)br.ReadB();
    (void)br.ReadBL();
    (void)br.ReadBD();
    (void)br.ReadBL();
    (void)br.ReadBD();
    const std::int32_t n = br.ReadBL();
    if (n < 0 || n > kMaxHatchAngles)
        throw io::BitStreamError("SECTIONVIEWSTYLE num_hatch_angles 越界=" + std::to_string(n));
    for (std::int32_t i = 0; i < n; ++i) (void)br.ReadBD();
}

void WalkDetailTail(io::BitReader& br, DwgVersion source, VsWalk* w) {
    (void)br.ReadBL();
    TakeVsColor(br, source, w);
    (void)br.ReadBL();
    TakeVsColor(br, source, w);
    (void)br.ReadRC();
}

VsWalk WalkViewStyle(io::BitReader& br, DwgVersion source, std::int16_t code) {
    VsWalk w;
    const std::int32_t mdoc = br.ReadBS();
    if (mdoc != 0) throw io::BitStreamError("视图样式 mdoc_class_version≠0");
    (void)br.ReadTV();
    (void)br.ReadB();
    const std::int32_t cv = br.ReadBS();
    if (cv != 0) throw io::BitStreamError("视图样式 class_version≠0");
    (void)br.ReadBL();
    TakeVsColor(br, source, &w);
    (void)br.ReadBD();
    if (code == kTypeSectionViewStyle) {
        TakeVsColor(br, source, &w);
        (void)br.ReadBD();
        (void)br.ReadTV();
        (void)br.ReadBD();
        (void)br.ReadBL();
        TakeVsColor(br, source, &w);
        (void)br.ReadBL();
        TakeVsColor(br, source, &w);
        (void)br.ReadBD();
        (void)br.ReadBD();
        TakeVsColor(br, source, &w);
        (void)br.ReadBD();
        (void)br.ReadBL();
        (void)br.ReadBD();
        (void)br.ReadBL();
        (void)br.ReadTV();
        TakeVsColor(br, source, &w);
        TakeVsColor(br, source, &w);
        (void)br.ReadTV();
    } else {
        (void)br.ReadTV();
        (void)br.ReadBD();
        (void)br.ReadRC();
        TakeVsColor(br, source, &w);
        (void)br.ReadBD();
        (void)br.ReadBL();
        TakeVsColor(br, source, &w);
        TakeVsColor(br, source, &w);
        (void)br.ReadBD();
        (void)br.ReadBL();
        (void)br.ReadBD();
        (void)br.ReadBL();
        (void)br.ReadTV();
    }
    w.tail_start = br.BitPosition();
    return w;
}

void WriteVsColor(io::BitWriter& body, const CmcSlot& c, bool dst_bare) {
    if (dst_bare) {
        body.WriteBS(static_cast<std::int16_t>(BareIndexForCmc(c)));
    } else {
        body.WriteBS(0);
        body.WriteBL(CmcRgbForBareIndex(c.index));
        body.WriteRC(0);
    }
}

void EmitViewStyleData(io::BitWriter& body, std::span<const std::uint8_t> data,
                       std::int64_t data_start, std::int64_t data_end, const VsWalk& w,
                       bool dst_bare) {
    std::int64_t cursor = data_start;
    for (const auto& c : w.colors) {
        if (c.start_bit > cursor)
            body.CopyBitsFrom(data, cursor, c.start_bit - cursor);
        WriteVsColor(body, c, dst_bare);
        cursor = c.end_bit;
    }
    if (data_end > cursor) body.CopyBitsFrom(data, cursor, data_end - cursor);
}

NamedObjectFrame ReencodeViewStyleImpl(std::span<const std::uint8_t> data,
                                       const FrameEnvelope& env, DwgVersion source,
                                       const format::TargetShape& dst, std::int16_t code) {
    ObjectHead head;
    std::string why;
    if (!TryParseObjectHead(data, env.body_bit, source, &head, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "公共头解不动（" + why + "）");
    if (code == kTypeSectionViewStyle && (IsR2007Plus(source) || dst.r2007_plus)) {
        if (source == dst.version)
            return IdentityFrame(data, env, env.raw_type_code, env.canonical_type_code,
                                 head.own.value);
        if (head.num_reactors > kMaxVsReactors)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "num_reactors 越界=" + std::to_string(head.num_reactors));
        return ReencodeSectionViewStyleCrossR2007(data, env, source, dst, head);
    }

    if (code == kTypeDetailViewStyle && (IsR2007Plus(source) || dst.r2007_plus)) {
        if (source == dst.version)
            return IdentityFrame(data, env, env.raw_type_code, env.canonical_type_code,
                                 head.own.value);
        if (head.num_reactors > kMaxVsReactors)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "num_reactors 越界=" + std::to_string(head.num_reactors));
        return ReencodeDetailViewStyleCrossR2007(data, env, source, dst, head);
    }
    if (IsR2007Plus(source) || dst.r2007_plus)
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "R2007+ 集中串区（本刀只覆盖 AC1015↔AC1018）");
    if (source == dst.version)
        return IdentityFrame(data, env, env.raw_type_code, env.canonical_type_code,
                             head.own.value);
    if (head.num_reactors > kMaxVsReactors)
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "num_reactors 越界=" + std::to_string(head.num_reactors));

    VsWalk walk;
    try {
        io::BitReader br(data);
        br.SeekBits(head.body_start_bit);
        walk = WalkViewStyle(br, source, code);
        if (source == DwgVersion::kAc1015) {

            if (code == kTypeSectionViewStyle) WalkSectionTail(br, &walk);
            else WalkDetailTail(br, source, &walk);
            walk.tail_present = true;
            if (br.BitPosition() != env.hs)
                return Refuse(env.raw_type_code, env.canonical_type_code, head,
                              "数据区停点不闭合（尾段末未落句柄流起点）");
        } else if (br.BitPosition() == env.hs) {
            walk.tail_present = false;
        } else {
            if (code == kTypeSectionViewStyle) WalkSectionTail(br, &walk);
            else WalkDetailTail(br, source, &walk);
            if (br.BitPosition() != env.hs)
                return Refuse(env.raw_type_code, env.canonical_type_code, head,
                              "尾段探测不闭合（typed 尾段末未落句柄流起点）");
            walk.tail_present = true;
        }
    } catch (const io::BitStreamError& ex) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      std::string("数据区解不动（") + ex.what() + "）");
    }
    if (!dst.r2004_plus && !walk.tail_present)
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "AC1018 源无 typed 尾段（AC1015 该尾段恒在，源值补不出）");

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
    EmitViewStyleData(body, data, head.body_start_bit, env.hs, walk, !dst.r2004_plus);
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

}

NamedObjectFrame ReencodeViewStyleFrame(std::span<const std::uint8_t> data,
                                        const FrameEnvelope& env, DwgVersion source,
                                        const format::TargetShape& dst, std::int16_t code) {
    return ReencodeViewStyleImpl(data, env, source, dst, code);
}

NamedObjectFrame ReencodeCellStyleMapFrame(std::span<const std::uint8_t> data,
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
        return ReencodeCellStyleMapCrossR2007(data, env, source, dst, head);

    if (env.hs <= head.body_start_bit)
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "数据区为空（句柄流起点未越过公共头末）");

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
    body.CopyBitsFrom(data, head.body_start_bit, env.hs - head.body_start_bit);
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

NamedObjectFrame ReencodeTableStyleFrame(std::span<const std::uint8_t> data,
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
        return ReencodeTableStyleCrossR2007(data, env, source, dst, head);
    if (env.hs <= head.body_start_bit)
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "数据区为空（句柄流起点未越过公共头末）");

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
    body.CopyBitsFrom(data, head.body_start_bit, env.hs - head.body_start_bit);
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

}
}
