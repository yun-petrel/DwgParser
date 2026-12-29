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

constexpr std::uint32_t kMlsClassVersion = 2;
constexpr std::uint32_t kMlsAttachDir = 0;
constexpr std::uint32_t kMlsAttachTop = 9;
constexpr std::uint32_t kMlsAttachBottom = 9;
constexpr bool kMlsTextExtended = false;

constexpr bool IsR2013Plus(DwgVersion v) noexcept {
    return static_cast<std::uint16_t>(v) >= static_cast<std::uint16_t>(DwgVersion::kAc1027);
}

struct MLeaderCrossWalk {
    std::int64_t cv_start = 0;
    std::int64_t cv_end = 0;
    bool has_class_version = false;
    std::int64_t seg1_start = 0;
    std::int64_t seg1_end = 0;
    std::int64_t desc_start = 0;
    std::int64_t desc_end = 0;
    std::int64_t seg2_start = 0;
    std::int64_t seg2_end = 0;
    std::int64_t tdef_start = 0;
    std::int64_t tdef_end = 0;
    std::int64_t seg3_end = 0;
    std::int64_t seg4_end = 0;
    std::int64_t tail_bs_end = 0;
    std::int64_t tail_te_start = 0;
    bool has_text_extended = false;
    std::int64_t scalar_end = 0;
    std::vector<CmcSlot> cmcs;
    std::string description;
    std::string text_default;
};

bool ReadMLeaderCrossWalk(std::span<const std::uint8_t> data, const FrameEnvelope& env,
                          DwgVersion source, const ObjectHead& head, MLeaderCrossWalk* w,
                          std::string* why) {
    const auto fail = [why](std::string reason) {
        if (why != nullptr) *why = std::move(reason);
        return false;
    };
    const bool central = IsR2007Plus(source);
    const bool r2010 = IsR2010Plus(source);
    const bool src_bare = source == DwgVersion::kAc1015;
    try {
        io::BitReader br(data);
        br.SeekBits(head.body_start_bit);
        if (r2010) {
            w->cv_start = br.BitPosition();
            (void)br.ReadBS();
            w->cv_end = br.BitPosition();
            w->has_class_version = true;
        }
        w->seg1_start = br.BitPosition();
        auto cmc = [&] {
            CmcSlot c = ReadCmcSlot(br, src_bare);
            if (src_bare && (c.index < 0 || c.index > 257))
                return fail("MLEADERSTYLE 色索引越界=" + std::to_string(c.index));
            w->cmcs.push_back(c);
            return true;
        };
        (void)br.ReadBS();
        (void)br.ReadBS();
        (void)br.ReadBS();
        (void)br.ReadBL();
        (void)br.ReadBD();
        (void)br.ReadBD();
        (void)br.ReadBS();
        if (!cmc()) return false;
        (void)br.ReadBL();
        (void)br.ReadB();
        (void)br.ReadBD();
        (void)br.ReadB();
        (void)br.ReadBD();
        w->seg1_end = br.BitPosition();

        w->desc_start = br.BitPosition();
        if (!central) w->description = br.ReadTV();
        w->desc_end = br.BitPosition();

        w->seg2_start = br.BitPosition();
        (void)br.ReadBD();
        w->seg2_end = br.BitPosition();

        w->tdef_start = br.BitPosition();
        if (!central) w->text_default = br.ReadTV();
        w->tdef_end = br.BitPosition();

        (void)br.ReadBS();
        (void)br.ReadBS();
        (void)br.ReadBS();
        (void)br.ReadBS();
        if (!cmc()) return false;
        w->seg3_end = br.BitPosition();

        (void)br.ReadBD();
        (void)br.ReadB();
        (void)br.ReadB();
        (void)br.ReadBD();
        if (!cmc()) return false;
        (void)br.ReadBD();
        (void)br.ReadBD();
        (void)br.ReadBD();
        (void)br.ReadB();
        (void)br.ReadBD();
        (void)br.ReadB();
        (void)br.ReadBS();
        (void)br.ReadBD();
        (void)br.ReadB();
        (void)br.ReadB();
        (void)br.ReadBD();
        w->seg4_end = br.BitPosition();

        if (r2010) {
            (void)br.ReadBS();
            (void)br.ReadBS();
            (void)br.ReadBS();
            w->tail_bs_end = br.BitPosition();
            if (IsR2013Plus(source)) {
                w->tail_te_start = br.BitPosition();
                (void)br.ReadB();
                w->has_text_extended = true;
            }
        }
        w->scalar_end = br.BitPosition();

        if (!central) {
            if (w->scalar_end != env.hs)
                return fail("数据区停点不闭合（末位未落句柄流起点）");
            return true;
        }
        StringRegionSpan span;
        std::string span_why;
        if (!TryReadStringRegionSpan(data, env.hs, &span, &span_why))
            return fail("集中串区定位失败（" + span_why + "）");
        if (!span.has_strings) return fail("R2007+ MLEADERSTYLE 无串页脚（has_strings=0）");
        if (w->scalar_end != span.stream_start)
            return fail("标量停点未恰落串区起点（Δ=" +
                        std::to_string(w->scalar_end - span.stream_start) + " 位）");
        std::vector<std::string> strings;
        std::int64_t end = 0;
        if (!ReadTuStrings(data, span.stream_start, span.footer_start, 2, &strings, &end,
                           &span_why))
            return fail("串区两枚 TU 解不动（" + span_why + "）");
        if (end != span.footer_start)
            return fail("串区未被两枚 TU 恰好解释完（形制不符）");
        w->description = std::move(strings[0]);
        w->text_default = std::move(strings[1]);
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
                 const MLeaderCrossWalk& w, std::int64_t start, std::int64_t end, bool src_bare,
                 bool dst_bare, std::string* why) {
    return EmitFamilyData(body, data, start, end, SlotsIn(w.cmcs, start, end), src_bare,
                          dst_bare, why);
}

}

NamedObjectFrame ReencodeMLeaderStyleCrossR2007(std::span<const std::uint8_t> data,
                                                const FrameEnvelope& env, DwgVersion source,
                                                const format::TargetShape& dst,
                                                const ObjectHead& head) {
    const auto refuse = [&](const std::string& reason) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head, reason);
    };
    const bool src_r2007 = IsR2007Plus(source);
    const bool src_r2010 = IsR2010Plus(source);
    const bool dst_r2007 = dst.r2007_plus;
    const bool dst_r2010 = dst.r2010_plus;
    const bool src_bare = source == DwgVersion::kAc1015;
    const bool dst_bare = dst.version == DwgVersion::kAc1015;

    MLeaderCrossWalk w;
    std::string why;
    if (!ReadMLeaderCrossWalk(data, env, source, head, &w, &why)) return refuse(why);

    if (dst_r2007) {
        if (!TuCentralFits(w.description) || !TuCentralFits(w.text_default))
            return refuse("串超出 TU 长度域");
    } else if (!TvInlineFits(w.description) || !TvInlineFits(w.text_default)) {
        return refuse("串超出 TV 长度域");
    }

    HandleStreamHead hs_head;
    std::vector<io::HandleReference> trailing;
    std::int64_t hs_src_end = env.hs;
    if (!ReadHandleStreamTail(data, env.hs, source, head, 4, &hs_head, &trailing, &hs_src_end,
                              &why))
        return refuse(why);

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);

    if (dst_r2010) {
        if (w.has_class_version)
            body.CopyBitsFrom(data, w.cv_start, w.cv_end - w.cv_start);
        else
            body.WriteBS(static_cast<std::int16_t>(kMlsClassVersion));
    }

    if (!EmitSegment(body, data, w, w.seg1_start, w.seg1_end, src_bare, dst_bare, &why))
        return refuse(why);

    if (!dst_r2007) WriteTvInline(body, w.description);
    if (!EmitSegment(body, data, w, w.seg2_start, w.seg2_end, src_bare, dst_bare, &why))
        return refuse(why);
    if (!dst_r2007) WriteTvInline(body, w.text_default);
    if (!EmitSegment(body, data, w, w.tdef_end, w.seg3_end, src_bare, dst_bare, &why))
        return refuse(why);
    if (!EmitSegment(body, data, w, w.seg3_end, w.seg4_end, src_bare, dst_bare, &why))
        return refuse(why);

    if (dst_r2010) {
        if (src_r2010) {
            body.CopyBitsFrom(data, w.seg4_end, w.tail_bs_end - w.seg4_end);
        } else {
            body.WriteBS(static_cast<std::int16_t>(kMlsAttachDir));
            body.WriteBS(static_cast<std::int16_t>(kMlsAttachTop));
            body.WriteBS(static_cast<std::int16_t>(kMlsAttachBottom));
        }
        if (IsR2013Plus(dst.version)) {
            if (w.has_text_extended)
                body.CopyBitsFrom(data, w.tail_te_start, 1);
            else
                body.WriteB(kMlsTextExtended);
        }
    }

    NamedObjectFrame out;
    out.raw_type_code = env.raw_type_code;
    out.canonical_type_code = env.canonical_type_code;
    out.own_handle = head.own.value;

    if (dst_r2007) {
        const StringRegionWrite region = EmitStringRegion(body, {w.description, w.text_default});
        if (region.hs_local < 0) return refuse("串区重发不可表达（位长越界）");
        WriteHandleStreamHead(body, hs_head, head, dst);
        for (const auto& r : trailing) body.WriteHandleRef(r.code, r.value);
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
    for (const auto& r : trailing) body.WriteHandleRef(r.code, r.value);
    CopyTailPadding(body, data, hs_src_end, env, source == dst.version);

    out.status = NamedObjectStatus::kReencoded;
    out.bytes = AssembleFrame(body, hs_local, dst.version);
    return out;
}

}
}
