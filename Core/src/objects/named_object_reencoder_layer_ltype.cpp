#include "named_object_reencoder_internal.hpp"

#include <cstdint>
#include <string>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"

#include "edit_ops_strings.hpp"
#include "string_region_writer.hpp"

namespace dwg::core::objects {
namespace named_object_detail {

namespace {

struct LayerCmc {
    std::int16_t index = 0;
    std::uint32_t rgb = 0;
    std::uint8_t flag = 0;
    std::string name;
    std::string book;
};

struct LayerDataR2007 {
    std::string name;
    std::int16_t xref_resolved = 0;
    std::int16_t flag0 = 0;
    LayerCmc color;
    std::vector<std::string> strings;
};

bool ReadLayerCmc(io::BitReader& br, bool bare, LayerCmc* out) {
    out->index = br.ReadBS();
    if (bare) {
        out->flag = 0;
        out->rgb = 0;
        return true;
    }
    out->rgb = static_cast<std::uint32_t>(br.ReadBL());
    out->flag = br.ReadRC();
    if (out->flag < 4) {
        if ((out->flag & 1) != 0) out->name = br.ReadTV();
        if ((out->flag & 2) != 0) out->book = br.ReadTV();
    }
    return true;
}

std::size_t LayerCmcStringCount(std::uint8_t flag) {
    std::size_t n = 0;
    if ((flag & 1) != 0) ++n;
    if ((flag & 2) != 0) ++n;
    return n;
}

bool EmitLayerHandles(io::BitWriter& body, std::span<const std::uint8_t> data,
                      const FrameEnvelope& env, DwgVersion source, DwgVersion target,
                      const ObjectHead& head, std::int64_t* src_end, std::string* why) {
    const bool src_r2013_plus = source >= DwgVersion::kAc1027;
    const bool dst_r2013_plus = target >= DwgVersion::kAc1027;
    const int expect = !IsR2007Plus(source) ? 3 : (src_r2013_plus ? 5 : 4);
    HandleStreamHead hs_head;
    std::vector<io::HandleReference> tail;
    if (!ReadHandleStreamTail(data, env.hs, source, head, expect, &hs_head, &tail, src_end,
                              why))
        return false;
    std::vector<io::HandleReference> out;
    const io::HandleReference empty{5, 0};
    if (!IsR2007Plus(source)) {
        out = {tail[0], tail[1], empty, tail[2]};
        if (dst_r2013_plus) out.push_back(empty);
    } else if (!IsR2007Plus(target)) {

        out = {tail[0], tail[1], tail[3]};
    } else {
        out = {tail[0], tail[1], tail[2], tail[3]};
        if (dst_r2013_plus) out.push_back(src_r2013_plus ? tail[4] : empty);
    }
    WriteHandleStreamHead(body, hs_head, head, format::TargetShape::ForVersion(target));
    for (const auto& r : out) body.WriteHandleRef(r.code, r.value);
    return true;
}

NamedObjectFrame ReencodeLayerViaStringRegion(std::span<const std::uint8_t> data,
                                              const FrameEnvelope& env, DwgVersion source,
                                              const format::TargetShape& dst,
                                              const ObjectHead& head) {
    const auto refuse = [&](const std::string& reason) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head, reason);
    };
    LayerDataR2007 src;
    bool has_cmc_names = false;
    try {
        io::BitReader br(data);
        br.SeekBits(head.body_start_bit);
        if (IsR2007Plus(source)) {

            StringRegionSpan region;
            if (!TryReadStringRegionSpan(data, env.hs, &region, nullptr))
                return refuse("R2007+ 串区定位失败（帧尾三元组不合）");
            if (!region.has_strings) return refuse("R2007+ LAYER 无串区（名字无承载）");
            src.xref_resolved = br.ReadBS();
            src.flag0 = br.ReadBS();
            (void)ReadLayerCmc(br, false, &src.color);
            if (br.BitPosition() != region.stream_start)
                return refuse("数据区停点不闭合（CMC 末未落串区起点）");
            const std::size_t n = 1 + LayerCmcStringCount(src.color.flag);
            std::int64_t end = 0;
            if (!ReadTuStrings(data, region.stream_start, region.footer_start, n, &src.strings,
                               &end, nullptr))
                return refuse("串区 TU 解不动");
            if (end != region.footer_start) return refuse("串区未被 TU 恰好解释完（形制不符）");
            src.name = src.strings[0];
            has_cmc_names = n > 1;
        } else {

            src.name = br.ReadTV();
            (void)br.ReadB();
            src.xref_resolved = br.ReadBS();
            (void)br.ReadB();
            src.flag0 = br.ReadBS();
            const bool bare = !IsR2004Plus(source);
            (void)ReadLayerCmc(br, bare, &src.color);
            has_cmc_names = (src.color.flag < 4) && (src.color.flag & 3) != 0;
            if (br.BitPosition() != env.hs)
                return refuse("数据区停点不闭合（颜色槽末未落句柄流起点）");
        }
    } catch (const io::BitStreamError& ex) {
        return refuse(std::string("数据区解不动（") + ex.what() + "）");
    }

    std::vector<std::string> strings;
    strings.push_back(src.name);
    if (has_cmc_names) {
        if ((src.color.flag & 1) != 0) strings.push_back(src.color.name);
        if ((src.color.flag & 2) != 0) strings.push_back(src.color.book);
    }

    if (dst.r2007_plus) {
        io::BitWriter body;
        BeginBody(body, env.raw_type_code, dst.version);
        WriteObjectHead(body, data, head, source, dst);
        body.WriteBS(src.xref_resolved);
        body.WriteBS(src.flag0);
        if (!IsR2004Plus(source)) {

            const std::int16_t idx = (src.color.index == 256) ? 0 : src.color.index;
            body.WriteBS(idx);
            body.WriteBL(CmcRgbForBareIndex(src.color.index));
            body.WriteRC(0);
        } else {
            body.WriteBS(src.color.index);
            body.WriteBL(src.color.rgb);
            body.WriteRC(src.color.flag);
        }
        const StringRegionWrite region = EmitStringRegion(body, strings);
        std::int64_t hs_src_end = env.hs;
        std::string why;
        if (!EmitLayerHandles(body, data, env, source, dst.version, head, &hs_src_end, &why))
            return refuse(why);
        CopyTailPadding(body, data, hs_src_end, env, source == dst.version);
        NamedObjectFrame out;
        out.bytes = AssembleFrameChecked(body, region, dst.version, &why);
        if (out.bytes.empty()) return refuse("装壳自证失败（" + why + "）");
        out.status = NamedObjectStatus::kReencoded;
        out.raw_type_code = env.raw_type_code;
        out.canonical_type_code = env.canonical_type_code;
        out.own_handle = head.own.value;
        return out;
    }

    const bool dst_bare = !dst.r2004_plus;
    if (dst_bare && has_cmc_names)
        return refuse("R2007+ 色名/色簿串在 AC1015 无槽位（不静默丢）");
    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);
    WriteTvInline(body, src.name);
    body.WriteB(true);
    body.WriteBS(src.xref_resolved);
    body.WriteB(src.xref_resolved == 256);
    body.WriteBS(src.flag0);
    if (dst_bare) {
        body.WriteBS(static_cast<std::int16_t>(BareIndexForCmc([&] {
            CmcSlot c;
            c.index = src.color.index;
            c.rgb = src.color.rgb;
            c.flag = src.color.flag;
            c.has_name_strings = has_cmc_names;
            return c;
        }())));
    } else {
        body.WriteBS(src.color.index);
        body.WriteBL(src.color.rgb);
        body.WriteRC(src.color.flag);
        if ((src.color.flag & 1) != 0) WriteTvInline(body, src.color.name);
        if ((src.color.flag & 2) != 0) WriteTvInline(body, src.color.book);
    }
    const std::int64_t hs_local = body.BitPosition();
    std::int64_t hs_src_end = env.hs;
    std::string why;
    if (!EmitLayerHandles(body, data, env, source, dst.version, head, &hs_src_end, &why))
        return refuse(why);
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

NamedObjectFrame ReencodeLayerFrame(std::span<const std::uint8_t> data, const FrameEnvelope& env,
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
        return ReencodeLayerViaStringRegion(data, env, source, dst, head);

    const bool src_bare = !IsR2004Plus(source);
    CmcSlot color;
    try {
        io::BitReader br(data);
        br.SeekBits(head.body_start_bit);
        const std::string name = br.ReadTV();
        if (name.empty())
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "LAYER 名字为空（位位置不符）");
        (void)br.ReadB();
        (void)br.ReadBS();
        (void)br.ReadB();
        (void)br.ReadBS();
        if (src_bare) {
            color.start_bit = br.BitPosition();
            color.index = br.ReadBS();
            color.end_bit = br.BitPosition();
        } else {
            color = ReadCmcSlot(br, false);
        }
        if (br.BitPosition() != env.hs)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "数据区停点不闭合（颜色槽末未落句柄流起点）");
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
    body.CopyBitsFrom(data, head.body_start_bit, color.start_bit - head.body_start_bit);
    if (!dst.r2004_plus) {
        if (color.has_name_strings)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "AC1018 色名/色簿串在 AC1015 无槽位（不静默丢）");
        body.WriteBS(static_cast<std::int16_t>(BareIndexForCmc(color)));
    } else {

        body.WriteBS(0);
        body.WriteBL(CmcRgbForBareIndex(color.index));
        body.WriteRC(0);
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

namespace {

struct LtypeScalars {
    std::int64_t start = 0;
    std::int64_t end = 0;
    bool has_text = false;
};

bool WalkLtypeScalars(io::BitReader& br, LtypeScalars* out, std::string* why) {
    out->start = br.BitPosition();
    (void)br.ReadBD();
    (void)br.ReadRC();
    const int dashes = br.ReadRC();
    if (dashes < 0 || dashes > 256) {
        *why = "LTYPE num_dashes 越界（" + std::to_string(dashes) + "）";
        return false;
    }
    out->has_text = false;
    for (int i = 0; i < dashes; ++i) {
        (void)br.ReadBD();
        (void)br.ReadBS();
        (void)br.ReadRD();
        (void)br.ReadRD();
        (void)br.ReadBD();
        (void)br.ReadBD();
        const std::int16_t shape_flag = br.ReadBS();
        if ((shape_flag & 2) != 0) out->has_text = true;
    }
    out->end = br.BitPosition();
    return true;
}

NamedObjectFrame ReencodeLtypeViaStringRegion(std::span<const std::uint8_t> data,
                                              const FrameEnvelope& env, DwgVersion source,
                                              const format::TargetShape& dst,
                                              const ObjectHead& head) {
    const auto refuse = [&](const std::string& reason) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head, reason);
    };
    std::string name;
    std::string description;
    std::int16_t xref_resolved = 0;
    LtypeScalars scalars;
    try {
        io::BitReader br(data);
        br.SeekBits(head.body_start_bit);
        if (IsR2007Plus(source)) {
            StringRegionSpan region;
            if (!TryReadStringRegionSpan(data, env.hs, &region, nullptr) || !region.has_strings)
                return refuse("R2007+ 串区定位失败或串区缺席");
            xref_resolved = br.ReadBS();
            std::string why;
            if (!WalkLtypeScalars(br, &scalars, &why)) return refuse("LTYPE 划线走查失败");
            if (scalars.has_text) return refuse("文字线型（512B 文本区未建模，不硬搬）");
            if (scalars.end != region.stream_start)
                return refuse("数据区停点不闭合（划线末未落串区起点）");
            std::vector<std::string> strings;
            std::int64_t end = 0;
            if (!ReadTuStrings(data, region.stream_start, region.footer_start, 2, &strings, &end,
                               nullptr))
                return refuse("串区 TU 解不动");
            if (end != region.footer_start) return refuse("串区未被 TU 恰好解释完（形制不符）");
            name = strings[0];
            description = strings[1];
        } else {
            name = br.ReadTV();
            (void)br.ReadB();
            xref_resolved = br.ReadBS();
            (void)br.ReadB();
            description = br.ReadTV();
            std::string why;
            if (!WalkLtypeScalars(br, &scalars, &why)) return refuse("LTYPE 划线走查失败");
            if (scalars.has_text) return refuse("文字线型（512B 文本区未建模，不硬搬）");

            for (int i = 0; i < 256; ++i) {
                if (br.ReadRC() != 0)
                    return refuse("LTYPE strings_area 非零（非文字线型应为全零）");
            }
            if (br.BitPosition() != env.hs)
                return refuse("数据区停点不闭合（strings_area 末未落句柄流起点）");
        }
    } catch (const io::BitStreamError& ex) {
        return refuse(std::string("数据区解不动（") + ex.what() + "）");
    }
    if (name.empty()) return refuse("LTYPE 名字为空（位位置不符）");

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
        const StringRegionWrite region_out = EmitStringRegion(body, {name, description});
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
    WriteTvInline(body, description);
    body.CopyBitsFrom(data, scalars.start, scalars.end - scalars.start);
    for (int i = 0; i < 256; ++i) body.WriteRC(0);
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

NamedObjectFrame ReencodeLtypeFrame(std::span<const std::uint8_t> data, const FrameEnvelope& env,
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
        return ReencodeLtypeViaStringRegion(data, env, source, dst, head);

    try {
        io::BitReader br(data);
        br.SeekBits(head.body_start_bit);
        if (br.ReadTV().empty())
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "LTYPE 名字为空（位位置不符）");
        (void)br.ReadB();
        (void)br.ReadBS();
        (void)br.ReadB();
        (void)br.ReadTV();
        LtypeScalars scalars;
        std::string walk_why;
        if (!WalkLtypeScalars(br, &scalars, &walk_why))
            return Refuse(env.raw_type_code, env.canonical_type_code, head, walk_why);
        if (scalars.has_text)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "文字线型（512B 文本区未建模，不硬搬）");
        for (int i = 0; i < 256; ++i) {
            if (br.ReadRC() != 0)
                return Refuse(env.raw_type_code, env.canonical_type_code, head,
                              "LTYPE strings_area 非零（非文字线型应为全零）");
        }
        if (br.BitPosition() != env.hs)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "数据区停点不闭合（strings_area 末未落句柄流起点）");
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
