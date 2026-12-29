#include "named_object_reencoder_internal.hpp"

#include <algorithm>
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

struct MlineAnchors {
    std::string name;
    std::string desc;
    std::int64_t scal_start = 0;
    std::int64_t scal_end = 0;
    std::int32_t num_lines = 0;
    std::vector<std::int64_t> lt_slot_end;
    std::vector<CmcSlot> cmcs;
    std::vector<std::pair<std::string, std::string>> cmc_names;
};

CmcSlot ReadMlineCmc(io::BitReader& br, bool bare, bool names_inline,
                     std::pair<std::string, std::string>* names) {
    CmcSlot c;
    c.start_bit = br.BitPosition();
    c.index = br.ReadBS();
    if (!bare) {
        c.rgb = static_cast<std::uint32_t>(br.ReadBL());
        c.flag = br.ReadRC();
        if (c.flag < 4) {
            if ((c.flag & 1) != 0) {
                c.has_name_strings = true;
                if (names_inline) names->first = br.ReadTV();
            }
            if ((c.flag & 2) != 0) {
                c.has_name_strings = true;
                if (names_inline) names->second = br.ReadTV();
            }
        }
    }
    c.end_bit = br.BitPosition();
    return c;
}

NamedObjectFrame ReencodeMlineStyleViaStringRegion(std::span<const std::uint8_t> data,
                                                   const FrameEnvelope& env,
                                                   DwgVersion source,
                                                   const format::TargetShape& dst,
                                                   const ObjectHead& head,
                                                   const LtypeTableOrder* ltype) {
    const auto refuse = [&](const std::string& reason) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head, reason);
    };
    const bool src1032 = source == DwgVersion::kAc1032;
    const bool dst1032 = dst.version == DwgVersion::kAc1032;
    if ((src1032 || dst1032) && ltype == nullptr)
        return refuse("跨 AC1032 界缺 LTYPE 表序上下文（文档级注入缺席）");
    if ((src1032 || dst1032) && ltype != nullptr && ltype->bylayer == 0)
        return refuse("LTYPE_CONTROL 尾接 byLayer 句柄缺席（AC1032 影射无锚）");

    const bool src_2007 = IsR2007Plus(source);
    constexpr std::int32_t kLtIndexByLayer = 32767;
    std::vector<std::int32_t> lt_indices;
    std::vector<std::uint64_t> lt_handles;
    MlineAnchors a;
    try {
        io::BitReader br(data);
        br.SeekBits(head.body_start_bit);
        if (!src_2007) {
            a.name = br.ReadTV();
            a.desc = br.ReadTV();
        }
        a.scal_start = br.BitPosition();
        (void)br.ReadBS();
        {
            std::pair<std::string, std::string> names;
            a.cmcs.push_back(ReadMlineCmc(br, !IsR2004Plus(source),
                                          !src_2007, &names));
            a.cmc_names.push_back(std::move(names));
        }
        (void)br.ReadBD();
        (void)br.ReadBD();
        const std::int16_t num_lines = br.ReadRC();
        if (num_lines < 0 || num_lines > 256)
            return refuse("num_lines 越界（" + std::to_string(num_lines) + "）");
        a.num_lines = num_lines;
        for (std::int16_t i = 0; i < num_lines; ++i) {
            (void)br.ReadBD();
            std::pair<std::string, std::string> names;
            a.cmcs.push_back(ReadMlineCmc(br, !IsR2004Plus(source),
                                          !src_2007, &names));
            a.cmc_names.push_back(std::move(names));
            if (!src1032) {
                lt_indices.push_back(br.ReadBS());
                a.lt_slot_end.push_back(br.BitPosition());
            }
        }
        a.scal_end = br.BitPosition();
    } catch (const io::BitStreamError& ex) {
        return refuse(std::string("数据区解不动（") + ex.what() + "）");
    }

    if (src_2007) {
        StringRegionSpan region;
        if (!TryReadStringRegionSpan(data, env.hs, &region, nullptr) || !region.has_strings)
            return refuse("R2007+ 串区定位失败或串区缺席");
        if (a.scal_end != region.stream_start)
            return refuse("数据区停点不闭合（lt_index 末未落串区起点）");
        std::size_t count = 2;
        for (const auto& c : a.cmcs) {
            if (c.flag < 4) count += ((c.flag & 1) != 0 ? 1 : 0) + ((c.flag & 2) != 0 ? 1 : 0);
        }
        std::vector<std::string> strings;
        std::int64_t end = 0;
        if (!ReadTuStrings(data, region.stream_start, region.footer_start, count, &strings,
                           &end, nullptr))
            return refuse("串区 TU 解不动");
        if (end != region.footer_start) return refuse("串区未被 TU 恰好解释完（形制不符）");
        a.name = strings[0];
        a.desc = strings[1];
        std::size_t k = 2;
        for (std::size_t i = 0; i < a.cmcs.size(); ++i) {
            const auto& c = a.cmcs[i];
            if (c.flag < 4 && (c.flag & 1) != 0) a.cmc_names[i].first = strings[k++];
            if (c.flag < 4 && (c.flag & 2) != 0) a.cmc_names[i].second = strings[k++];
        }
    } else if (a.scal_end != env.hs) {
        return refuse("数据区停点不闭合（lt_index 末未落句柄流起点）");
    }

    HandleStreamHead hs_head;
    std::vector<io::HandleReference> rest;
    std::int64_t hs_src_end = env.hs;
    try {
        io::BitReader hb(data);
        hb.SeekBits(env.hs);
        ReadHandleStreamHead(hb, source, head, &hs_head);
        if (!src1032) {
            ReadHandleStreamRest(hb, (env.frame_end - 2) * 8, &rest, &hs_src_end);
        } else {

            const std::int64_t crc_bit = (env.frame_end - 2) * 8;
            lt_handles.reserve(static_cast<std::size_t>(a.num_lines));
            for (std::int16_t i = 0; i < a.num_lines; ++i) {
                if (hb.BitPosition() + 8 > crc_bit)
                    return refuse("AC1032 句柄流尾段不足 num_lines 枚（行线型句柄缺席）");
                const io::HandleReference ref = hb.ReadHandle();
                if (ref.code != 5) return refuse("AC1032 行线型尾段引用码非 5（位形不符）");
                lt_handles.push_back(ref.Resolve(head.own.value));
            }
            hs_src_end = hb.BitPosition();
            const std::int64_t pad = crc_bit - hs_src_end;
            if (pad < 0 || pad >= 8)
                return refuse("AC1032 句柄流尾垫越界（" + std::to_string(pad) + " 位）");
        }
    } catch (const io::BitStreamError& ex) {
        return refuse(std::string("句柄流解不动（") + ex.what() + "）");
    }

    const bool dst_bare = !dst.r2004_plus;
    const bool src_bare = !IsR2004Plus(source);
    const auto cmc_name_count = [](const CmcSlot& c) {
        return c.flag < 4 ? ((c.flag & 1) != 0 ? 1 : 0) + ((c.flag & 2) != 0 ? 1 : 0) : 0;
    };

    const auto hex_handle = [](std::uint64_t v) {
        if (v == 0) return std::string("0");
        std::string s;
        for (; v != 0; v >>= 4) s.insert(s.begin(), "0123456789ABCDEF"[v & 0xF]);
        return s;
    };
    std::vector<std::int32_t> dst_indices(static_cast<std::size_t>(a.num_lines), 0);
    std::vector<std::uint64_t> dst_handles(static_cast<std::size_t>(a.num_lines), 0);
    for (std::int32_t i = 0; i < a.num_lines; ++i) {
        const auto k = static_cast<std::size_t>(i);
        if (dst1032) {
            std::uint64_t h = 0;
            if (src1032) {
                h = lt_handles[k];
            } else {
                if (lt_indices[k] != kLtIndexByLayer)
                    return refuse("行线型索引 " + std::to_string(lt_indices[k]) +
                                  " 在 AC1032 的句柄影射未取证（只有 32767=BYLAYER 有实证），不猜");
                h = ltype->bylayer;
            }
            if (h == 0) return refuse("AC1032 行线型句柄为空（无空槽回填谱）");
            dst_handles[k] = h;
        } else {
            std::int32_t idx = 0;
            if (src1032) {
                if (lt_handles[k] != ltype->bylayer)
                    return refuse("AC1032 行线型句柄 0x" + hex_handle(lt_handles[k]) +
                                  " 的 lt_index 回填未取证（只有 BYLAYER=32767 有实证），不猜");
                idx = kLtIndexByLayer;
            } else {
                idx = lt_indices[k];
            }
            dst_indices[k] = idx;
        }
    }

    const bool need_rebuild = src_bare != dst_bare || src1032 || dst1032;
    std::string why_rebuild;
    const auto emit_scalars = [&](io::BitWriter& body) -> bool {
        if (dst_bare) {
            for (const auto& c : a.cmcs) {
                if (cmc_name_count(c) != 0) {
                    why_rebuild = "R2007+ 色名/色簿串在 AC1015 无槽位（不静默丢）";
                    return false;
                }
            }
        }
        if (!need_rebuild) {
            body.CopyBitsFrom(data, a.scal_start, a.scal_end - a.scal_start);
            return true;
        }
        std::int64_t cursor = a.scal_start;
        for (std::size_t i = 0; i < a.cmcs.size(); ++i) {
            const auto& c = a.cmcs[i];
            if (c.start_bit > cursor) body.CopyBitsFrom(data, cursor, c.start_bit - cursor);
            if (dst_bare) {
                body.WriteBS(static_cast<std::int16_t>(BareIndexForCmc(c)));
            } else if (src_bare) {
                body.WriteBS(c.index == 256 ? 0 : c.index);
                body.WriteBL(CmcRgbForBareIndex(c.index));
                body.WriteRC(0);
            } else {
                body.WriteBS(c.index);
                body.WriteBL(c.rgb);
                body.WriteRC(c.flag);
                if (c.flag < 4) {
                    if ((c.flag & 1) != 0) WriteTvInline(body, a.cmc_names[i].first);
                    if ((c.flag & 2) != 0) WriteTvInline(body, a.cmc_names[i].second);
                }
            }
            if (i >= 1 && !dst1032)
                body.WriteBS(static_cast<std::int16_t>(dst_indices[i - 1]));

            cursor = (i >= 1 && !src1032) ? a.lt_slot_end[i - 1] : c.end_bit;
        }
        body.CopyBitsFrom(data, cursor, a.scal_end - cursor);
        return true;
    };

    if (dst.r2007_plus) {

        std::vector<std::string> strings{a.name, a.desc};
        for (std::size_t i = 0; i < a.cmcs.size(); ++i) {
            const auto& c = a.cmcs[i];
            if (c.flag < 4 && (c.flag & 1) != 0) strings.push_back(a.cmc_names[i].first);
            if (c.flag < 4 && (c.flag & 2) != 0) strings.push_back(a.cmc_names[i].second);
        }
        io::BitWriter body;
        BeginBody(body, env.raw_type_code, dst.version);
        WriteObjectHead(body, data, head, source, dst);
        if (!emit_scalars(body)) return refuse(why_rebuild);
        const StringRegionWrite region = EmitStringRegion(body, strings);
        if (region.hs_local < 0) return refuse("串区重发不可表达（位长越界）");
        WriteHandleStreamHead(body, hs_head, head, dst);
        for (const auto& r : rest) body.WriteHandleRef(r.code, r.value);
        if (dst1032) {
            for (std::int32_t i = 0; i < a.num_lines; ++i)
                body.WriteHandleRef(5, dst_handles[static_cast<std::size_t>(i)]);
        }
        CopyTailPadding(body, data, hs_src_end, env, source == dst.version);
        std::string why;
        NamedObjectFrame out;
        out.bytes = AssembleFrameChecked(body, region, dst.version, &why);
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
    WriteTvInline(body, a.name);
    WriteTvInline(body, a.desc);
    if (!emit_scalars(body)) return refuse(why_rebuild);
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

NamedObjectFrame ReencodeMlineStyleFrame(std::span<const std::uint8_t> data,
                                         const FrameEnvelope& env, DwgVersion source,
                                         const format::TargetShape& dst,
                                         const LtypeTableOrder* ltype_order) {
    ObjectHead head;
    std::string why;
    if (!TryParseObjectHead(data, env.body_bit, source, &head, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "公共头解不动（" + why + "）");
    if (source == dst.version)
        return IdentityFrame(data, env, env.raw_type_code, env.canonical_type_code,
                             head.own.value);
    if (IsR2007Plus(source) || dst.r2007_plus)
        return ReencodeMlineStyleViaStringRegion(data, env, source, dst, head, ltype_order);

    const bool src_bare = !IsR2004Plus(source);
    const bool dst_bare = !dst.r2004_plus;

    std::vector<CmcSlot> cmcs;
    try {
        io::BitReader br(data);
        br.SeekBits(head.body_start_bit);
        (void)br.ReadTV();
        (void)br.ReadTV();
        (void)br.ReadBS();
        cmcs.push_back(ReadCmcSlot(br, src_bare));
        (void)br.ReadBD();
        (void)br.ReadBD();
        const std::int16_t num_lines = br.ReadRC();
        if (num_lines < 0 || num_lines > 256)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "num_lines 越界（" + std::to_string(num_lines) + "）");
        for (std::int16_t i = 0; i < num_lines; ++i) {
            (void)br.ReadBD();
            cmcs.push_back(ReadCmcSlot(br, src_bare));
            (void)br.ReadBS();
        }
        if (br.BitPosition() != env.hs)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "数据区停点不闭合（lt_index 末未落句柄流起点）");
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
    if (!EmitFamilyData(body, data, head.body_start_bit, env.hs, cmcs, src_bare, dst_bare,
                        &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "数据区 CMC 重发被拒（" + why + "）");
    const std::int64_t hs_local = body.BitPosition();
    WriteHandleStreamHead(body, hs_head, head, dst);
    for (const auto& r : rest) body.WriteHandleRef(r.code, r.value);
    CopyTailPadding(body, data, hs_src_end, env, source == dst.version);
    if (source != dst.version) {

        const int pad = static_cast<int>((8 - (body.BitPosition() & 7)) & 7);
        if (pad > 0) {
            const std::int64_t src_rem = (env.frame_end - 2) * 8 - hs_src_end;
            const int carry = static_cast<int>(
                std::min<std::int64_t>(pad, std::max<std::int64_t>(0, src_rem)));
            std::uint64_t bits = 0;
            if (carry > 0) {
                io::BitReader tail(data);
                tail.SeekBits(hs_src_end);
                bits = tail.ReadBits(carry);
            }
            body.WriteBits(bits, pad);
        }
    }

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
