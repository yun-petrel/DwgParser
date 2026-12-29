#include "named_object_reencoder_internal.hpp"

#include <string>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"

#include "edit_ops_strings.hpp"
#include "string_region_writer.hpp"

namespace dwg::core::objects {
namespace named_object_detail {

namespace {

struct StyleScalars {
    std::int64_t start = 0;
    std::int64_t end = 0;
};

bool WalkStyleScalars(io::BitReader& br, StyleScalars* out) {
    out->start = br.BitPosition();
    (void)br.ReadB();
    (void)br.ReadB();
    (void)br.ReadBD();
    (void)br.ReadBD();
    (void)br.ReadBD();
    (void)br.ReadRC();
    (void)br.ReadBD();
    out->end = br.BitPosition();
    return true;
}

NamedObjectFrame ReencodeStyleViaStringRegion(std::span<const std::uint8_t> data,
                                              const FrameEnvelope& env, DwgVersion source,
                                              const format::TargetShape& dst,
                                              const ObjectHead& head) {
    const auto refuse = [&](const std::string& reason) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head, reason);
    };
    std::string name;
    std::string font;
    std::string bigfont;
    std::int16_t xref_resolved = 0;
    StyleScalars scalars;
    try {
        io::BitReader br(data);
        br.SeekBits(head.body_start_bit);
        if (IsR2007Plus(source)) {
            StringRegionSpan region;
            if (!TryReadStringRegionSpan(data, env.hs, &region, nullptr) || !region.has_strings)
                return refuse("R2007+ 串区定位失败或串区缺席");
            xref_resolved = br.ReadBS();
            (void)WalkStyleScalars(br, &scalars);
            if (scalars.end != region.stream_start)
                return refuse("数据区停点不闭合（last_height 末未落串区起点）");
            std::vector<std::string> strings;
            std::int64_t end = 0;
            if (!ReadTuStrings(data, region.stream_start, region.footer_start, 3, &strings, &end,
                               nullptr))
                return refuse("串区 TU 解不动");
            if (end != region.footer_start) return refuse("串区未被 TU 恰好解释完（形制不符）");
            name = strings[0];
            font = strings[1];
            bigfont = strings[2];
        } else {
            name = br.ReadTV();
            (void)br.ReadB();
            xref_resolved = br.ReadBS();
            (void)br.ReadB();
            (void)WalkStyleScalars(br, &scalars);
            font = br.ReadTV();
            bigfont = br.ReadTV();
            if (br.BitPosition() != env.hs)
                return refuse("数据区停点不闭合（bigfont 末未落句柄流起点）");
        }
    } catch (const io::BitStreamError& ex) {
        return refuse(std::string("数据区解不动（") + ex.what() + "）");
    }

    HandleStreamHead hs_head;
    std::vector<io::HandleReference> rest;
    std::int64_t hs_src_end = env.hs;
    try {
        io::BitReader hb(data);
        hb.SeekBits(env.hs);
        ReadHandleStreamHead(hb, source, head, &hs_head);
        ReadHandleStreamRest(hb, (env.frame_end - 2) * 8, &rest, &hs_src_end);
    } catch (const io::BitStreamError& ex) {
        return refuse(std::string("句柄流解不动（") + ex.what() + "）");
    }

    if (dst.r2007_plus) {
        io::BitWriter body;
        BeginBody(body, env.raw_type_code, dst.version);
        WriteObjectHead(body, data, head, source, dst);
        body.WriteBS(xref_resolved);
        body.CopyBitsFrom(data, scalars.start, scalars.end - scalars.start);
        const StringRegionWrite region_out = EmitStringRegion(body, {name, font, bigfont});
        if (region_out.hs_local < 0) return refuse("串区重发不可表达（位长越界）");
        WriteHandleStreamHead(body, hs_head, head, dst);
        for (const auto& r : rest) body.WriteHandleRef(r.code, r.value);
        CopyTailPadding(body, data, hs_src_end, env, source == dst.version);
        std::string why;
        NamedObjectFrame out;
        out.bytes = AssembleFrameChecked(body, region_out, dst.version, &why);
        if (out.bytes.empty()) return refuse("装壳自证失败（" + why + "）");
        out.status = NamedObjectStatus::kReencoded;
        out.raw_type_code = env.raw_type_code;
        out.canonical_type_code = env.canonical_type_code;
        out.own_handle = head.own.value;
        return out;
    }

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);

    WriteObjectHead(body, data, head, source, dst);
    WriteTvInline(body, name);
    body.WriteB(true);
    body.WriteBS(xref_resolved);
    body.WriteB(xref_resolved == 256);
    body.CopyBitsFrom(data, scalars.start, scalars.end - scalars.start);
    WriteTvInline(body, font);
    WriteTvInline(body, bigfont);
    const std::int64_t hs_local = body.BitPosition();
    WriteHandleStreamHead(body, hs_head, head, dst);
    for (const auto& r : rest) body.WriteHandleRef(r.code, r.value);
    CopyTailPadding(body, data, hs_src_end, env, source == dst.version);
    NamedObjectFrame out;
    out.bytes = AssembleFrame(body, hs_local, dst.version);
    out.status = NamedObjectStatus::kReencoded;
    out.raw_type_code = env.raw_type_code;
    out.canonical_type_code = env.canonical_type_code;
    out.own_handle = head.own.value;
    return out;
}

}

NamedObjectFrame ReencodeStyleFrame(std::span<const std::uint8_t> data, const FrameEnvelope& env,
                                    DwgVersion source, const format::TargetShape& dst) {
    ObjectHead head;
    std::string why;
    if (!TryParseObjectHead(data, env.body_bit, source, &head, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "公共头解不动（" + why + "）");
    if (source == dst.version)
        return IdentityFrame(data, env, env.raw_type_code, env.canonical_type_code,
                             head.own.value);
    if (IsR2007Plus(source) || dst.r2007_plus)
        return ReencodeStyleViaStringRegion(data, env, source, dst, head);

    try {
        io::BitReader br(data);
        br.SeekBits(head.body_start_bit);
        (void)br.ReadTV();
        (void)br.ReadB();
        (void)br.ReadBS();
        (void)br.ReadB();
        StyleScalars scalars;
        (void)WalkStyleScalars(br, &scalars);
        (void)br.ReadTV();
        (void)br.ReadTV();
        if (br.BitPosition() != env.hs)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "数据区停点不闭合（bigfont 末未落句柄流起点）");
    } catch (const io::BitStreamError& ex) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      std::string("数据区解不动（") + ex.what() + "）");
    }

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
    out.bytes = AssembleFrame(body, hs_local, dst.version);
    out.status = NamedObjectStatus::kReencoded;
    out.raw_type_code = env.raw_type_code;
    out.canonical_type_code = env.canonical_type_code;
    out.own_handle = head.own.value;
    return out;
}

}
}
