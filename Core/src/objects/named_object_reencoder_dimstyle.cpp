#include "named_object_reencoder_internal.hpp"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"

#include "edit_ops_strings.hpp"
#include "string_region_writer.hpp"

namespace dwg::core::objects {
namespace named_object_detail {

namespace {

struct DimAnchors {
    std::int64_t scale_start = 0;
    std::int64_t scale_end = 0;
    std::int64_t head_end = 0;
    std::int64_t tol_end = 0;
    std::int64_t text_start = 0;
    std::int16_t dimarcsym = 0;
    std::int64_t run_to = 0;
    std::vector<CmcSlot> cmcs;
    std::vector<std::pair<std::string, std::string>> cmc_names;
    bool dimfxlon = false;
    std::int64_t fxlon_end = 0;
    std::int64_t before_lwd = 0;
    std::int64_t suffix_end = 0;
    std::int64_t end = 0;
};

std::size_t CmcNameCount(const CmcSlot& c) {
    if (c.flag >= 4) return 0;
    std::size_t n = 0;
    if ((c.flag & 1) != 0) ++n;
    if ((c.flag & 2) != 0) ++n;
    return n;
}

CmcSlot ReadDimCmcInline(io::BitReader& br, bool names_inline,
                         std::pair<std::string, std::string>* names = nullptr) {
    CmcSlot c;
    c.start_bit = br.BitPosition();
    c.index = br.ReadBS();
    c.rgb = static_cast<std::uint32_t>(br.ReadBL());
    c.flag = br.ReadRC();
    if (names_inline && c.flag < 4) {
        if ((c.flag & 1) != 0) {
            const std::string n = br.ReadTV();
            if (names != nullptr) names->first = n;
            c.has_name_strings = true;
        }
        if ((c.flag & 2) != 0) {
            const std::string n = br.ReadTV();
            if (names != nullptr) names->second = n;
            c.has_name_strings = true;
        }
    }
    c.end_bit = br.BitPosition();
    return c;
}

bool ReadDimstyleFrameData(io::BitReader& br, DwgVersion source, DimAnchors* a) {

    a->scale_start = br.BitPosition();
    for (int i = 0; i < 9; ++i) (void)br.ReadBD();
    a->scale_end = br.BitPosition();
    a->head_end = a->scale_end;
    if (IsR2007Plus(source)) {
        (void)br.ReadBD();
        (void)br.ReadBD();
        (void)br.ReadBS();

        a->cmcs.push_back(ReadDimCmcInline(br, false));
        a->cmc_names.emplace_back();
        a->head_end = br.BitPosition();
    }

    for (int i = 0; i < 6; ++i) (void)br.ReadB();
    for (int i = 0; i < 3; ++i) (void)br.ReadBS();

    a->tol_end = br.BitPosition();
    a->text_start = a->tol_end;
    if (IsR2007Plus(source)) {
        a->dimarcsym = br.ReadBS();
        a->text_start = br.BitPosition();
    }

    for (int i = 0; i < 9; ++i) (void)br.ReadBD();
    (void)br.ReadB();
    (void)br.ReadBS();

    for (int i = 0; i < 4; ++i) (void)br.ReadB();
    for (int i = 0; i < 3; ++i) {
        std::pair<std::string, std::string> names;
        if (IsR2007Plus(source)) {
            a->cmcs.push_back(ReadDimCmcInline(br, false));
        } else if (IsR2004Plus(source)) {
            a->cmcs.push_back(ReadDimCmcInline(br, true, &names));
        } else {
            CmcSlot c;
            c.start_bit = br.BitPosition();
            c.index = br.ReadBS();
            c.end_bit = br.BitPosition();
            a->cmcs.push_back(c);
        }
        a->cmc_names.push_back(std::move(names));
    }

    a->run_to = a->cmcs[IsR2007Plus(source) ? 1 : 0].start_bit;

    for (int i = 0; i < 10; ++i) (void)br.ReadBS();
    (void)br.ReadBS();
    (void)br.ReadB();
    (void)br.ReadB();
    (void)br.ReadBS();
    (void)br.ReadBS();
    (void)br.ReadBS();
    (void)br.ReadBS();
    (void)br.ReadB();
    (void)br.ReadBS();
    a->before_lwd = br.BitPosition();
    a->suffix_end = a->before_lwd;
    a->fxlon_end = a->before_lwd;
    if (IsR2007Plus(source)) {
        a->dimfxlon = br.ReadB();
        a->fxlon_end = br.BitPosition();
        if (source >= DwgVersion::kAc1024) {
            (void)br.ReadB();
            (void)br.ReadBD();
            (void)br.ReadBD();
        }
        a->suffix_end = br.BitPosition();
    }
    (void)br.ReadBS();
    (void)br.ReadBS();
    (void)br.ReadB();
    a->end = br.BitPosition();
    return true;
}

void EmitDimCmc(io::BitWriter& body, const CmcSlot& c, bool dst_bare, bool src_bare,
                const std::pair<std::string, std::string>& names) {
    if (dst_bare) {
        body.WriteBS(static_cast<std::int16_t>(BareIndexForCmc(c)));
        return;
    }
    if (src_bare) {

        body.WriteBS(c.index == 256 ? 0 : c.index);
        body.WriteBL(CmcRgbForBareIndex(c.index));
        body.WriteRC(0);
        return;
    }
    body.WriteBS(c.index);
    body.WriteBL(c.rgb);
    body.WriteRC(c.flag);
    if (c.flag < 4) {
        if ((c.flag & 1) != 0) WriteTvInline(body, names.first);
        if ((c.flag & 2) != 0) WriteTvInline(body, names.second);
    }
}

NamedObjectFrame ReencodeDimstyleViaStringRegion(std::span<const std::uint8_t> data,
                                                 const FrameEnvelope& env, DwgVersion source,
                                                 const format::TargetShape& dst,
                                                 const ObjectHead& head) {
    const auto refuse = [&](const std::string& reason) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head, reason);
    };
    std::string name;
    std::string dimpost;
    std::string dimapost;
    std::string mzf_a;
    std::string mzf_b;
    std::int16_t xref_resolved = 0;
    DimAnchors a;
    try {
        io::BitReader br(data);
        br.SeekBits(head.body_start_bit);
        if (IsR2007Plus(source)) {
            StringRegionSpan region;
            if (!TryReadStringRegionSpan(data, env.hs, &region, nullptr) || !region.has_strings)
                return refuse("R2007+ 串区定位失败或串区缺席");
            xref_resolved = br.ReadBS();
            if (!ReadDimstyleFrameData(br, source, &a))
                return refuse("DIMSTYLE 标量走查失败");
            if (a.end != region.stream_start)
                return refuse("数据区停点不闭合（flag0 末未落串区起点）");
            const bool five = source >= DwgVersion::kAc1024;
            std::size_t count = five ? 5 : 3;
            if (!five) {
                for (const auto& c : a.cmcs) count += CmcNameCount(c);
            } else {
                for (const auto& c : a.cmcs) {
                    if (CmcNameCount(c) != 0)
                        return refuse("R2010+ CMC 色名与 5TU 混排形制未建模（不硬搬）");
                }
            }
            std::vector<std::string> strings;
            std::int64_t end = 0;
            if (!ReadTuStrings(data, region.stream_start, region.footer_start, count, &strings,
                               &end, nullptr))
                return refuse("串区 TU 解不动");
            if (end != region.footer_start) return refuse("串区未被 TU 恰好解释完（形制不符）");
            name = strings[0];
            dimpost = strings[1];
            dimapost = strings[2];
            if (five) {
                mzf_a = strings[3];
                mzf_b = strings[4];
            } else {
                std::size_t k = 3;
                for (const auto& c : a.cmcs) {
                    std::pair<std::string, std::string> names;
                    if ((c.flag < 4) && (c.flag & 1) != 0) names.first = strings[k++];
                    if ((c.flag < 4) && (c.flag & 2) != 0) names.second = strings[k++];
                    a.cmc_names.push_back(std::move(names));
                }
            }
        } else {
            name = br.ReadTV();
            (void)br.ReadB();
            xref_resolved = br.ReadBS();
            (void)br.ReadB();
            dimpost = br.ReadTV();
            dimapost = br.ReadTV();
            if (!ReadDimstyleFrameData(br, source, &a))
                return refuse("DIMSTYLE 标量走查失败");
            if (a.end != env.hs) return refuse("数据区停点不闭合（flag0 末未落句柄流起点）");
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

    const std::size_t main_from = IsR2007Plus(source) ? 1 : 0;

    if (dst.r2007_plus) {

        if (!IsR2007Plus(source)) {
            for (std::size_t i = main_from; i < a.cmcs.size(); ++i) {
                if (CmcNameCount(a.cmcs[i]) != 0)
                    return refuse("源档 CMC 色名/色簿串未落库（升档不硬搬）");
            }
        }
        std::vector<std::string> strings{name, dimpost, dimapost};
        if (IsR2010Plus(dst.version)) {
            for (std::size_t i = main_from; i < a.cmcs.size(); ++i) {
                if (CmcNameCount(a.cmcs[i]) != 0)
                    return refuse("R2010+ 目标 CMC 色名形制未建模（不硬搬）");
            }
            strings.push_back(mzf_a);
            strings.push_back(mzf_b);
        } else {

            std::size_t idx = 0;
            for (std::size_t i = 0; i < a.cmcs.size(); ++i) {
                const auto& c = a.cmcs[i];
                if ((c.flag < 4) && (c.flag & 1) != 0)
                    strings.push_back(IsR2007Plus(source) ? a.cmc_names[i].first : std::string());
                if ((c.flag < 4) && (c.flag & 2) != 0)
                    strings.push_back(IsR2007Plus(source) ? a.cmc_names[i].second : std::string());
                ++idx;
            }
            (void)idx;
        }

        io::BitWriter body;
        BeginBody(body, env.raw_type_code, dst.version);
        WriteObjectHead(body, data, head, source, dst);
        body.WriteBS(xref_resolved);
        body.CopyBitsFrom(data, a.scale_start, a.scale_end - a.scale_start);

        if (IsR2007Plus(source)) {
            body.CopyBitsFrom(data, a.scale_end, a.head_end - a.scale_end);
        } else {

            body.WriteBD(1.0);
            body.WriteBD(0.7853981633974483);
            body.WriteBS(0);
            body.WriteBS(0);
            body.WriteBL(CmcRgbForBareIndex(0));
            body.WriteRC(0);
        }
        body.CopyBitsFrom(data, a.head_end, a.tol_end - a.head_end);

        body.WriteBS(IsR2007Plus(source) ? a.dimarcsym : 0);
        body.CopyBitsFrom(data, a.text_start, a.run_to - a.text_start);

        for (std::size_t i = 0; i < 3; ++i) {
            const auto& c = a.cmcs[main_from + i];
            if (IsR2007Plus(source)) {
                body.CopyBitsFrom(data, c.start_bit, c.end_bit - c.start_bit);
            } else {
                EmitDimCmc(body, c, false, !IsR2004Plus(source),
                           a.cmc_names[main_from + i]);
            }
        }
        body.CopyBitsFrom(data, a.cmcs.back().end_bit, a.before_lwd - a.cmcs.back().end_bit);

        if (IsR2007Plus(source)) {
            body.CopyBitsFrom(data, a.before_lwd, a.fxlon_end - a.before_lwd);
            if (IsR2010Plus(dst.version)) {
                if (source >= DwgVersion::kAc1024) {
                    body.CopyBitsFrom(data, a.fxlon_end, a.suffix_end - a.fxlon_end);
                } else {
                    body.WriteB(false);
                    body.WriteBD(0.0);
                    body.WriteBD(0.0);
                }
            }
        } else {
            body.WriteB(false);
            if (IsR2010Plus(dst.version)) {
                body.WriteB(false);
                body.WriteBD(0.0);
                body.WriteBD(0.0);
            }
        }
        body.CopyBitsFrom(data, a.suffix_end, a.end - a.suffix_end);
        const StringRegionWrite region_out = EmitStringRegion(body, strings);
        if (region_out.hs_local < 0) return refuse("串区重发不可表达（位长越界）");
        WriteHandleStreamHead(body, hs_head, head, dst);
        for (const auto& r : rest) body.WriteHandleRef(r.code, r.value);

        if (!IsR2007Plus(source)) {
            for (int i = 0; i < 3; ++i) body.WriteHandleRef(5, 0);
        }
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

    const bool dst_bare = !dst.r2004_plus;
    for (std::size_t i = 0; i < 3; ++i) {
        const auto& c = a.cmcs[main_from + i];
        if (dst_bare && CmcNameCount(c) != 0)
            return refuse("AC1018 色名/色簿串在 AC1015 无槽位（不静默丢）");
    }
    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);
    WriteTvInline(body, name);
    body.WriteB(true);
    body.WriteBS(xref_resolved);
    body.WriteB(xref_resolved == 256);
    WriteTvInline(body, dimpost);
    WriteTvInline(body, dimapost);
    body.CopyBitsFrom(data, a.scale_start, a.scale_end - a.scale_start);
    body.CopyBitsFrom(data, a.head_end, a.tol_end - a.head_end);

    body.CopyBitsFrom(data, a.text_start, a.run_to - a.text_start);
    for (std::size_t i = 0; i < 3; ++i) {
        const std::size_t idx = main_from + i;
        EmitDimCmc(body, a.cmcs[idx], dst_bare, !IsR2004Plus(source),
                   a.cmc_names[idx]);
    }
    body.CopyBitsFrom(data, a.cmcs.back().end_bit, a.before_lwd - a.cmcs.back().end_bit);
    body.CopyBitsFrom(data, a.suffix_end, a.end - a.suffix_end);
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

NamedObjectFrame ReencodeDimstyleFrame(std::span<const std::uint8_t> data,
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
        return ReencodeDimstyleViaStringRegion(data, env, source, dst, head);

    DimAnchors a;
    try {
        io::BitReader br(data);
        br.SeekBits(head.body_start_bit);
        (void)br.ReadTV();
        (void)br.ReadB();
        (void)br.ReadBS();
        (void)br.ReadB();
        (void)br.ReadTV();
        (void)br.ReadTV();
        if (!ReadDimstyleFrameData(br, source, &a))
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "DIMSTYLE 标量走查失败");
        if (a.end != env.hs)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "数据区停点不闭合（flag0 末未落句柄流起点）");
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
    if (!EmitFamilyData(body, data, head.body_start_bit, env.hs, a.cmcs,
                        !IsR2004Plus(source),
                        !IsR2004Plus(dst.version), &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head, why);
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
