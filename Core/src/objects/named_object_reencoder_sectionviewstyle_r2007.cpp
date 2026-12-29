#include "named_object_reencoder_internal.hpp"

#include <cstdint>
#include <string>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/object_frame.hpp"

#include "edit_ops_strings.hpp"
#include "string_region_writer.hpp"

namespace dwg::core::objects {
namespace named_object_detail {

namespace {

constexpr std::int32_t kMaxVsReactors = 8;
constexpr std::int32_t kMaxHatchAngles = 1024;

constexpr std::int32_t kVsViewstyleFlags = 0;

constexpr bool IsR2018Plus(DwgVersion v) noexcept {
    return static_cast<std::uint16_t>(v) >= static_cast<std::uint16_t>(DwgVersion::kAc1032);
}

struct VsCrossWalk {
    std::int64_t s_mdoc_start = 0;
    std::int64_t s_mdoc_end = 0;
    std::int64_t s_ismod_start = 0;
    std::int64_t s_ismod_end = 0;
    std::int64_t s_vf_start = 0;
    std::int64_t s_vf_end = 0;
    bool has_vf = false;
    std::int64_t s_main_start = 0;
    std::int64_t s_main_end = 0;
    std::int64_t s_mid_start = 0;
    std::int64_t s_mid_end = 0;
    std::int64_t s_hcolor_start = 0;
    std::int64_t s_hcolor_end = 0;
    std::int64_t s_tail_start = 0;
    std::int64_t s_tail_end = 0;
    bool tail_present = false;
    std::int64_t scalar_end = 0;
    std::vector<CmcSlot> colors;
    std::string description;
    std::string display_name;
    std::string exclude;
    std::string pattern;
    std::string hatch;
    std::vector<std::string> extra;
};

bool ReadVsColor(io::BitReader& br, DwgVersion source, std::vector<CmcSlot>* colors,
                 std::string* why) {
    CmcSlot c = ReadCmcSlot(br, source == DwgVersion::kAc1015);
    if (source != DwgVersion::kAc1015 && c.flag != 0) {
        if (why != nullptr) *why = "视图样式 CMC flag≠0（色名/色簿串本族无槽位）";
        return false;
    }
    colors->push_back(c);
    return true;
}

bool WalkSectionTail(io::BitReader& br, std::string* why) {
    (void)br.ReadBD();
    (void)br.ReadBL();
    (void)br.ReadB();
    (void)br.ReadB();
    (void)br.ReadBL();
    (void)br.ReadBD();
    (void)br.ReadBL();
    (void)br.ReadBD();
    const std::int32_t n = br.ReadBL();
    if (n < 0 || n > kMaxHatchAngles) {
        if (why != nullptr)
            *why = "SECTIONVIEWSTYLE num_hatch_angles 越界=" + std::to_string(n);
        return false;
    }
    for (std::int32_t i = 0; i < n; ++i) (void)br.ReadBD();
    return true;
}

bool ReadVsCrossWalk(std::span<const std::uint8_t> data, const FrameEnvelope& env,
                     DwgVersion source, std::int64_t body_start, VsCrossWalk* w,
                     std::string* why) {
    const auto fail = [why](std::string reason) {
        if (why != nullptr) *why = std::move(reason);
        return false;
    };
    const bool central = IsR2007Plus(source);
    const bool r2018 = IsR2018Plus(source);
    try {
        io::BitReader br(data);
        br.SeekBits(body_start);
        w->s_mdoc_start = br.BitPosition();
        const std::int32_t mdoc = br.ReadBS();
        w->s_mdoc_end = br.BitPosition();
        if (mdoc != 0) return fail("mdoc_class_version≠0=" + std::to_string(mdoc));

        if (!central) w->description = br.ReadTV();
        w->s_ismod_start = br.BitPosition();
        (void)br.ReadB();
        w->s_ismod_end = br.BitPosition();
        if (r2018) {
            w->s_vf_start = br.BitPosition();
            (void)br.ReadBL();
            w->s_vf_end = br.BitPosition();
            w->has_vf = true;
        }

        w->s_main_start = br.BitPosition();
        const std::int32_t cv = br.ReadBS();
        if (cv != 0) return fail("class_version≠0=" + std::to_string(cv));
        (void)br.ReadBL();
        if (!ReadVsColor(br, source, &w->colors, why)) return false;
        (void)br.ReadBD();
        if (!ReadVsColor(br, source, &w->colors, why)) return false;
        (void)br.ReadBD();
        w->s_main_end = br.BitPosition();

        if (!central) w->exclude = br.ReadTV();
        w->s_mid_start = br.BitPosition();
        (void)br.ReadBD();
        (void)br.ReadBL();
        if (!ReadVsColor(br, source, &w->colors, why)) return false;
        (void)br.ReadBL();
        if (!ReadVsColor(br, source, &w->colors, why)) return false;
        (void)br.ReadBD();
        (void)br.ReadBD();
        if (!ReadVsColor(br, source, &w->colors, why)) return false;
        (void)br.ReadBD();
        (void)br.ReadBL();
        (void)br.ReadBD();
        (void)br.ReadBL();
        w->s_mid_end = br.BitPosition();

        if (!central) w->pattern = br.ReadTV();
        w->s_hcolor_start = br.BitPosition();
        if (!ReadVsColor(br, source, &w->colors, why)) return false;
        if (!ReadVsColor(br, source, &w->colors, why)) return false;
        w->s_hcolor_end = br.BitPosition();

        if (!central) w->hatch = br.ReadTV();

        w->s_tail_start = br.BitPosition();
        if (!central && source != DwgVersion::kAc1015) {
            if (w->s_tail_start == env.hs) {
                w->tail_present = false;
                w->s_tail_end = w->s_tail_start;
            } else {
                const std::int64_t keep = w->s_tail_start;
                std::string tail_why;
                if (!WalkSectionTail(br, &tail_why) || br.BitPosition() != env.hs) {
                    br.SeekBits(keep);
                    w->tail_present = false;
                    w->s_tail_end = keep;
                } else {
                    w->s_tail_end = br.BitPosition();
                    w->tail_present = true;
                }
            }
        } else {
            if (!WalkSectionTail(br, why)) return false;
            w->s_tail_end = br.BitPosition();
            w->tail_present = true;
        }
        w->scalar_end = w->s_tail_end;

        if (!central) {
            if (w->scalar_end != env.hs)
                return fail("数据区停点不闭合（末位未落句柄流起点）");
            return true;
        }
        StringRegionSpan span;
        std::string span_why;
        if (!TryReadStringRegionSpan(data, env.hs, &span, &span_why))
            return fail("集中串区定位失败（" + span_why + "）");
        if (!span.has_strings) return fail("R2007+ SECTIONVIEWSTYLE 无串页脚（has_strings=0）");
        if (w->scalar_end != span.stream_start)
            return fail("标量停点未恰落串区起点（Δ=" +
                        std::to_string(w->scalar_end - span.stream_start) + " 位）");

        const std::size_t need = 4 + (r2018 ? 1u : 0u);
        std::vector<std::string> pool;
        std::int64_t end = 0;
        bool pool_ok = false;
        std::string pool_why;
        for (std::size_t n = need; n <= need + 4; ++n) {
            pool.clear();
            if (ReadTuStrings(data, span.stream_start, span.footer_start, n, &pool, &end,
                              &pool_why)) {
                pool_ok = true;
                break;
            }
        }
        if (!pool_ok)
            return fail("串池枚数不闭合（名义 " + std::to_string(need) + " 枚起未解尽：" +
                        pool_why + "）");
        std::size_t i = 0;
        w->description = std::move(pool[i++]);
        if (r2018) w->display_name = std::move(pool[i++]);
        w->exclude = std::move(pool[i++]);
        w->pattern = std::move(pool[i++]);
        w->hatch = std::move(pool[i++]);
        for (; i < pool.size(); ++i) w->extra.push_back(std::move(pool[i]));
        return true;
    } catch (const io::BitStreamError& ex) {
        return fail(std::string("数据区解不动（") + ex.what() + "）");
    }
}

struct DvsCrossWalk {
    std::int64_t s_mdoc_start = 0;
    std::int64_t s_mdoc_end = 0;
    std::int64_t s_ismod_start = 0;
    std::int64_t s_ismod_end = 0;
    std::int64_t s_vf_start = 0;
    std::int64_t s_vf_end = 0;
    bool has_vf = false;
    std::int64_t s_head_start = 0;
    std::int64_t s_head_end = 0;
    std::int64_t s_mid_start = 0;
    std::int64_t s_mid_end = 0;
    std::int64_t s_tail_start = 0;
    std::int64_t s_tail_end = 0;
    bool tail_present = false;
    std::int64_t scalar_end = 0;
    std::vector<CmcSlot> colors;
    std::string description;
    std::string display_name;
    std::string exclude;
    std::string pattern;
    std::vector<std::string> extra;
};

bool WalkDetailEdgeTail(io::BitReader& br, DwgVersion source, DvsCrossWalk* w,
                        std::string* why) {
    (void)br.ReadBL();
    if (!ReadVsColor(br, source, &w->colors, why)) return false;
    (void)br.ReadBL();
    if (!ReadVsColor(br, source, &w->colors, why)) return false;
    (void)br.ReadRC();
    return true;
}

bool ReadDvsCrossWalk(std::span<const std::uint8_t> data, const FrameEnvelope& env,
                      DwgVersion source, std::int64_t body_start, DvsCrossWalk* w,
                      std::string* why) {
    const auto fail = [why](std::string reason) {
        if (why != nullptr) *why = std::move(reason);
        return false;
    };
    const bool central = IsR2007Plus(source);
    const bool r2018 = IsR2018Plus(source);
    try {
        io::BitReader br(data);
        br.SeekBits(body_start);
        w->s_mdoc_start = br.BitPosition();
        const std::int32_t mdoc = br.ReadBS();
        w->s_mdoc_end = br.BitPosition();
        if (mdoc != 0) return fail("mdoc_class_version≠0=" + std::to_string(mdoc));

        if (!central) w->description = br.ReadTV();
        w->s_ismod_start = br.BitPosition();
        (void)br.ReadB();
        w->s_ismod_end = br.BitPosition();
        if (r2018) {
            w->s_vf_start = br.BitPosition();
            (void)br.ReadBL();
            w->s_vf_end = br.BitPosition();
            w->has_vf = true;
        }

        w->s_head_start = br.BitPosition();
        const std::int32_t cv = br.ReadBS();
        if (cv != 0) return fail("class_version≠0=" + std::to_string(cv));
        (void)br.ReadBL();
        if (!ReadVsColor(br, source, &w->colors, why)) return false;
        (void)br.ReadBD();
        w->s_head_end = br.BitPosition();

        if (!central) w->exclude = br.ReadTV();
        w->s_mid_start = br.BitPosition();
        (void)br.ReadBD();
        (void)br.ReadRC();
        if (!ReadVsColor(br, source, &w->colors, why)) return false;
        (void)br.ReadBD();
        (void)br.ReadBL();
        if (!ReadVsColor(br, source, &w->colors, why)) return false;
        if (!ReadVsColor(br, source, &w->colors, why)) return false;
        (void)br.ReadBD();
        (void)br.ReadBL();
        (void)br.ReadBD();
        (void)br.ReadBL();
        w->s_mid_end = br.BitPosition();

        if (!central) w->pattern = br.ReadTV();
        w->s_tail_start = br.BitPosition();
        if (!central && source != DwgVersion::kAc1015) {
            if (w->s_tail_start == env.hs) {
                w->tail_present = false;
                w->s_tail_end = w->s_tail_start;
            } else {
                const std::int64_t keep = w->s_tail_start;
                const std::size_t colors_before = w->colors.size();
                std::string tail_why;
                if (!WalkDetailEdgeTail(br, source, w, &tail_why) ||
                    br.BitPosition() != env.hs) {
                    br.SeekBits(keep);
                    w->colors.resize(colors_before);
                    w->tail_present = false;
                    w->s_tail_end = keep;
                } else {
                    w->s_tail_end = br.BitPosition();
                    w->tail_present = true;
                }
            }
        } else {
            if (!WalkDetailEdgeTail(br, source, w, why)) return false;
            w->s_tail_end = br.BitPosition();
            w->tail_present = true;
        }
        w->scalar_end = w->s_tail_end;

        if (!central) {
            if (w->scalar_end != env.hs)
                return fail("数据区停点不闭合（末位未落句柄流起点）");
            return true;
        }
        StringRegionSpan span;
        std::string span_why;
        if (!TryReadStringRegionSpan(data, env.hs, &span, &span_why))
            return fail("集中串区定位失败（" + span_why + "）");
        if (!span.has_strings) return fail("R2007+ DETAILVIEWSTYLE 无串页脚（has_strings=0）");
        if (w->scalar_end != span.stream_start)
            return fail("标量停点未恰落串区起点（Δ=" +
                        std::to_string(w->scalar_end - span.stream_start) + " 位）");

        const std::size_t need = 3 + (r2018 ? 1u : 0u);
        std::vector<std::string> pool;
        std::int64_t end = 0;
        bool pool_ok = false;
        std::string pool_why;
        for (std::size_t n = need; n <= need + 4; ++n) {
            pool.clear();
            if (ReadTuStrings(data, span.stream_start, span.footer_start, n, &pool, &end,
                              &pool_why)) {
                pool_ok = true;
                break;
            }
        }
        if (!pool_ok)
            return fail("串池枚数不闭合（名义 " + std::to_string(need) + " 枚起未解尽：" +
                        pool_why + "）");
        std::size_t i = 0;
        w->description = std::move(pool[i++]);
        if (r2018) w->display_name = std::move(pool[i++]);
        w->exclude = std::move(pool[i++]);
        w->pattern = std::move(pool[i++]);
        for (; i < pool.size(); ++i) w->extra.push_back(std::move(pool[i]));
        return true;
    } catch (const io::BitStreamError& ex) {
        return fail(std::string("数据区解不动（") + ex.what() + "）");
    }
}

std::vector<CmcSlot> SlotsIn(const std::vector<CmcSlot>& all, std::int64_t start,
                             std::int64_t end) {
    std::vector<CmcSlot> out;
    for (const auto& c : all)
        if (c.start_bit >= start && c.end_bit <= end) out.push_back(c);
    return out;
}

bool EmitSegment(io::BitWriter& body, std::span<const std::uint8_t> data,
                 const std::vector<CmcSlot>& colors, std::int64_t start, std::int64_t end,
                 bool src_bare, bool dst_bare, std::string* why) {
    return EmitFamilyData(body, data, start, end, SlotsIn(colors, start, end), src_bare,
                          dst_bare, why);
}

bool EmitSegment(io::BitWriter& body, std::span<const std::uint8_t> data,
                 const VsCrossWalk& w, std::int64_t start, std::int64_t end, bool src_bare,
                 bool dst_bare, std::string* why) {
    return EmitSegment(body, data, w.colors, start, end, src_bare, dst_bare, why);
}

void CopySegment(io::BitWriter& body, std::span<const std::uint8_t> data, std::int64_t start,
                 std::int64_t end) {
    if (end > start) body.CopyBitsFrom(data, start, end - start);
}

}

NamedObjectFrame ReencodeSectionViewStyleCrossR2007(std::span<const std::uint8_t> data,
                                                    const FrameEnvelope& env, DwgVersion source,
                                                    const format::TargetShape& dst,
                                                    const ObjectHead& head) {
    const auto refuse = [&](const std::string& reason) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head, reason);
    };
    const bool src_r2007 = IsR2007Plus(source);
    const bool src_r2018 = IsR2018Plus(source);
    const bool dst_r2007 = dst.r2007_plus;
    const bool dst_r2018 = IsR2018Plus(dst.version);
    const bool src_bare = source == DwgVersion::kAc1015;
    const bool dst_bare = dst.version == DwgVersion::kAc1015;

    VsCrossWalk w;
    std::string why;
    if (!ReadVsCrossWalk(data, env, source, head.body_start_bit, &w, &why)) return refuse(why);

    if (dst_r2007) {
        for (const std::string* s : {&w.description, &w.exclude, &w.pattern, &w.hatch})
            if (!TuCentralFits(*s)) return refuse("串超出 TU 长度域");
        if (dst_r2018 && !TuCentralFits(w.display_name))
            return refuse("display_name 超出 TU 长度域");
    } else {
        for (const std::string* s : {&w.description, &w.exclude, &w.pattern, &w.hatch})
            if (!TvInlineFits(*s)) return refuse("串超出 TV 长度域");
    }

    if (!w.tail_present && !dst.r2004_plus)
        return refuse("AC1018 源无 typed 尾段（AC1015 该尾段恒在，源值补不出）");
    if (!w.tail_present && dst_r2007)
        return refuse("AC1018 源无 typed 尾段（R2007+ 该尾段恒在，源值补不出）");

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

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);

    CopySegment(body, data, w.s_mdoc_start, w.s_mdoc_end);
    if (!dst_r2007) WriteTvInline(body, w.description);
    CopySegment(body, data, w.s_ismod_start, w.s_ismod_end);
    if (dst_r2018) {
        if (w.has_vf) CopySegment(body, data, w.s_vf_start, w.s_vf_end);
        else body.WriteBL(kVsViewstyleFlags);
    }
    if (!EmitSegment(body, data, w, w.s_main_start, w.s_main_end, src_bare, dst_bare, &why))
        return refuse(why);
    if (!dst_r2007) WriteTvInline(body, w.exclude);
    if (!EmitSegment(body, data, w, w.s_mid_start, w.s_mid_end, src_bare, dst_bare, &why))
        return refuse(why);
    if (!dst_r2007) WriteTvInline(body, w.pattern);
    if (!EmitSegment(body, data, w, w.s_hcolor_start, w.s_hcolor_end, src_bare, dst_bare, &why))
        return refuse(why);
    if (!dst_r2007) WriteTvInline(body, w.hatch);
    if (w.tail_present) CopySegment(body, data, w.s_tail_start, w.s_tail_end);

    NamedObjectFrame out;
    out.raw_type_code = env.raw_type_code;
    out.canonical_type_code = env.canonical_type_code;
    out.own_handle = head.own.value;

    if (dst_r2007) {

        const std::string& display_name = w.has_vf ? w.display_name : w.description;
        std::vector<std::string> strings;
        strings.push_back(w.description);
        if (dst_r2018) strings.push_back(display_name);
        strings.push_back(w.exclude);
        strings.push_back(w.pattern);
        strings.push_back(w.hatch);
        for (const auto& s : w.extra) strings.push_back(s);
        const StringRegionWrite region = EmitStringRegion(body, strings);
        if (region.hs_local < 0) return refuse("串区重发不可表达（位长越界）");
        WriteHandleStreamHead(body, hs_head, head, dst);
        for (const auto& r : rest) body.WriteHandleRef(r.code, r.value);
        CopyTailPadding(body, data, hs_src_end, env, source == dst.version);

        std::string check_why;
        std::vector<std::uint8_t> bytes =
            AssembleFrameChecked(body, region, dst.version, &check_why);
        if (bytes.empty()) return refuse("装壳自证失败（" + check_why + "）");
        out.status = NamedObjectStatus::kReencoded;
        out.bytes = std::move(bytes);
        return out;
    }

    const std::int64_t hs_local = body.BitPosition();
    WriteHandleStreamHead(body, hs_head, head, dst);
    for (const auto& r : rest) body.WriteHandleRef(r.code, r.value);
    CopyTailPadding(body, data, hs_src_end, env, source == dst.version);

    out.status = NamedObjectStatus::kReencoded;
    out.bytes = AssembleFrame(body, hs_local, dst.version);
    return out;
}

NamedObjectFrame ReencodeDetailViewStyleCrossR2007(std::span<const std::uint8_t> data,
                                                   const FrameEnvelope& env, DwgVersion source,
                                                   const format::TargetShape& dst,
                                                   const ObjectHead& head) {
    const auto refuse = [&](const std::string& reason) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head, reason);
    };
    const bool src_r2018 = IsR2018Plus(source);
    const bool dst_r2007 = dst.r2007_plus;
    const bool dst_r2018 = IsR2018Plus(dst.version);
    const bool src_bare = source == DwgVersion::kAc1015;
    const bool dst_bare = dst.version == DwgVersion::kAc1015;

    DvsCrossWalk w;
    std::string why;
    if (!ReadDvsCrossWalk(data, env, source, head.body_start_bit, &w, &why)) return refuse(why);

    if (dst_r2007) {
        for (const std::string* s : {&w.description, &w.exclude, &w.pattern})
            if (!TuCentralFits(*s)) return refuse("串超出 TU 长度域");
        if (dst_r2018 && !TuCentralFits(w.display_name))
            return refuse("display_name 超出 TU 长度域");
    } else {
        for (const std::string* s : {&w.description, &w.exclude, &w.pattern})
            if (!TvInlineFits(*s)) return refuse("串超出 TV 长度域");
    }
    if (!w.tail_present && !dst.r2004_plus)
        return refuse("AC1018 源无 typed 尾段（AC1015 该尾段恒在，源值补不出）");
    if (!w.tail_present && dst_r2007)
        return refuse("AC1018 源无 typed 尾段（R2007+ 该尾段恒在，源值补不出）");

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

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);

    CopySegment(body, data, w.s_mdoc_start, w.s_mdoc_end);
    if (!dst_r2007) WriteTvInline(body, w.description);
    CopySegment(body, data, w.s_ismod_start, w.s_ismod_end);
    if (dst_r2018) {
        if (w.has_vf) CopySegment(body, data, w.s_vf_start, w.s_vf_end);
        else body.WriteBL(kVsViewstyleFlags);
    }
    if (!EmitSegment(body, data, w.colors, w.s_head_start, w.s_head_end, src_bare, dst_bare,
                     &why))
        return refuse(why);
    if (!dst_r2007) WriteTvInline(body, w.exclude);
    if (!EmitSegment(body, data, w.colors, w.s_mid_start, w.s_mid_end, src_bare, dst_bare, &why))
        return refuse(why);
    if (!dst_r2007) WriteTvInline(body, w.pattern);
    if (w.tail_present &&
        !EmitSegment(body, data, w.colors, w.s_tail_start, w.s_tail_end, src_bare, dst_bare,
                     &why))
        return refuse(why);

    NamedObjectFrame out;
    out.raw_type_code = env.raw_type_code;
    out.canonical_type_code = env.canonical_type_code;
    out.own_handle = head.own.value;

    if (dst_r2007) {

        const std::string& display_name = w.has_vf ? w.display_name : w.description;
        std::vector<std::string> strings;
        strings.push_back(w.description);
        if (dst_r2018) strings.push_back(display_name);
        strings.push_back(w.exclude);
        strings.push_back(w.pattern);
        for (const auto& s : w.extra) strings.push_back(s);
        const StringRegionWrite region = EmitStringRegion(body, strings);
        if (region.hs_local < 0) return refuse("串区重发不可表达（位长越界）");
        WriteHandleStreamHead(body, hs_head, head, dst);
        for (const auto& r : rest) body.WriteHandleRef(r.code, r.value);
        CopyTailPadding(body, data, hs_src_end, env, source == dst.version);

        std::string check_why;
        std::vector<std::uint8_t> bytes =
            AssembleFrameChecked(body, region, dst.version, &check_why);
        if (bytes.empty()) return refuse("装壳自证失败（" + check_why + "）");
        out.status = NamedObjectStatus::kReencoded;
        out.bytes = std::move(bytes);
        return out;
    }

    const std::int64_t hs_local = body.BitPosition();
    WriteHandleStreamHead(body, hs_head, head, dst);
    for (const auto& r : rest) body.WriteHandleRef(r.code, r.value);
    CopyTailPadding(body, data, hs_src_end, env, source == dst.version);

    out.status = NamedObjectStatus::kReencoded;
    out.bytes = AssembleFrame(body, hs_local, dst.version);
    return out;
}

}
}
