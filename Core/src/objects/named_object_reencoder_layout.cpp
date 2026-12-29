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

constexpr std::int64_t kMaxLayoutViewports = 4096;

struct LayoutWalk {
    std::int64_t paper_end = 0;
    std::int64_t media_start = 0;
    std::int64_t media_end = 0;
    std::int64_t window_end = 0;
    std::int64_t units_start = 0;
    std::int64_t units_end = 0;
    double paper_units = 0.0;
    double drawing_units = 0.0;
    std::int64_t style_end = 0;
    std::int64_t img_end0 = 0;
    std::int64_t shade_end = 0;
    std::int64_t layout_end = 0;
    std::int64_t extmax_end = 0;
    std::int64_t scal_end = 0;
    std::int64_t num_viewports = -1;
    std::string printer;
    std::string paper;
    std::string media;
    std::string stylesheet;
    std::string layout_name;
};

bool WalkLayoutData(std::span<const std::uint8_t> data, DwgVersion source,
                    const ObjectHead& head, LayoutWalk* w, std::string* why) {
    const bool is_r2000 = source == DwgVersion::kAc1015;
    const bool src_2007 = IsR2007Plus(source);
    try {
        io::BitReader br(data);
        br.SeekBits(head.body_start_bit);
        auto tv = [&br](std::string* sink) { *sink = br.ReadTV(); };
        auto bds = [&br](int n) {
            for (int i = 0; i < n; ++i) (void)br.ReadBD();
        };
        auto rds = [&br](int n) {
            for (int i = 0; i < n; ++i) (void)br.ReadRD();
        };
        if (src_2007) {
            w->paper_end = br.BitPosition();
        } else {
            tv(&w->printer);
            tv(&w->paper);
            w->paper_end = br.BitPosition();
        }
        (void)br.ReadBS();
        bds(6);
        w->media_start = br.BitPosition();
        if (!src_2007) tv(&w->media);
        w->media_end = br.BitPosition();
        bds(2);
        (void)br.ReadBS(); (void)br.ReadBS(); (void)br.ReadBS();
        bds(2);
        bds(2);
        w->window_end = br.BitPosition();
        if (is_r2000) bds(2);
        w->units_start = br.BitPosition();
        w->paper_units = br.ReadBD();
        w->drawing_units = br.ReadBD();
        w->units_end = br.BitPosition();
        if (!is_r2000 && !src_2007) tv(&w->stylesheet);
        w->style_end = br.BitPosition();
        (void)br.ReadBS();
        bds(1);
        bds(2);
        w->img_end0 = br.BitPosition();
        if (!is_r2000) {
            (void)br.ReadBS(); (void)br.ReadBS(); (void)br.ReadBS();
        }
        w->shade_end = br.BitPosition();
        if (!src_2007) tv(&w->layout_name);
        w->layout_end = br.BitPosition();
        (void)br.ReadBS();
        (void)br.ReadBS();
        bds(3);
        rds(2);
        rds(2);
        bds(9);
        bds(1);
        (void)br.ReadBS();
        bds(3);
        bds(3);
        w->extmax_end = br.BitPosition();
        w->scal_end = w->extmax_end;
        if (!is_r2000) {
            w->num_viewports = br.ReadBL();
            if (w->num_viewports < 0 || w->num_viewports > kMaxLayoutViewports) {
                *why = "num_viewports 越界=" + std::to_string(w->num_viewports);
                return false;
            }
            w->scal_end = br.BitPosition();
        }
    } catch (const io::BitStreamError& ex) {
        *why = std::string("数据区解不动（") + ex.what() + "）";
        return false;
    }
    return true;
}

void EmitTailRefs(io::BitWriter& body, const std::vector<io::HandleReference>& tail,
                  std::size_t from) {
    for (std::size_t i = from; i < tail.size(); ++i)
        body.WriteHandleRef(tail[i].code, tail[i].value);
}

void EmitCommonTailSlots(io::BitWriter& body, const std::vector<io::HandleReference>& tail,
                         std::size_t src_slots) {
    const std::size_t from = src_slots >= 4 ? src_slots - 4 : 0;
    for (std::size_t i = from; i < src_slots && i < tail.size(); ++i)
        body.WriteHandleRef(tail[i].code, tail[i].value);
}

NamedObjectFrame ReencodeLayoutViaStringRegion(std::span<const std::uint8_t> data,
                                               const FrameEnvelope& env, DwgVersion source,
                                               const format::TargetShape& dst,
                                               const ObjectHead& head) {
    const auto refuse = [&](const std::string& reason) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head, reason);
    };
    const bool src_2007 = IsR2007Plus(source);
    const bool src_r2000 = source == DwgVersion::kAc1015;
    LayoutWalk w;
    std::string why;
    if (!WalkLayoutData(data, source, head, &w, &why)) return refuse(why);

    if (src_2007) {
        StringRegionSpan region;
        if (!TryReadStringRegionSpan(data, env.hs, &region, nullptr) || !region.has_strings)
            return refuse("R2007+ 串区定位失败或串区缺席");
        if (w.scal_end != region.stream_start)
            return refuse("数据区停点不闭合（num_viewports 末未落串区起点）");
        std::vector<std::string> strings;
        std::int64_t end = 0;
        if (!ReadTuStrings(data, region.stream_start, region.footer_start, 5, &strings, &end,
                           nullptr))
            return refuse("串区 TU 解不动");
        if (end != region.footer_start) return refuse("串区未被 TU 恰好解释完（形制不符）");
        w.printer = strings[0];
        w.paper = strings[1];
        w.media = strings[2];
        w.stylesheet = strings[3];
        w.layout_name = strings[4];
    } else if (w.scal_end != env.hs) {
        return refuse("数据区停点不闭合（末位未落句柄流起点）");
    }

    const int src_slots = src_2007 ? 6 : (src_r2000 ? 4 : 5);
    const int nvp = static_cast<int>(w.num_viewports > 0 ? w.num_viewports : 0);
    const int tail_count = src_slots + nvp;
    HandleStreamHead hs_head;
    std::vector<io::HandleReference> tail;
    std::int64_t hs_src_end = env.hs;
    std::string hs_why;
    if (!ReadHandleStreamTail(data, env.hs, source, head, tail_count, &hs_head, &tail,
                              &hs_src_end, &hs_why))
        return refuse(hs_why);

    if (dst.r2007_plus) {
        std::vector<std::string> strings{w.printer, w.paper, w.media, w.stylesheet,
                                         w.layout_name};
        io::BitWriter body;
        BeginBody(body, env.raw_type_code, dst.version);
        WriteObjectHead(body, data, head, source, dst);
        body.CopyBitsFrom(data, w.paper_end, w.media_start - w.paper_end);
        body.CopyBitsFrom(data, w.media_end, w.window_end - w.media_end);
        if (src_r2000) {

            body.WriteBD(1.0);
            body.WriteBD(w.paper_units);
        } else {
            body.CopyBitsFrom(data, w.window_end, w.units_end - w.window_end);
        }
        body.CopyBitsFrom(data, w.style_end, w.img_end0 - w.style_end);
        if (src_r2000) {
            body.WriteBS(0);
            body.WriteBS(0);
            body.WriteBS(0);
        } else {
            body.CopyBitsFrom(data, w.img_end0, w.shade_end - w.img_end0);
        }
        body.CopyBitsFrom(data, w.layout_end, w.extmax_end - w.layout_end);
        if (src_r2000) {
            body.WriteBL(0);
        } else {
            body.CopyBitsFrom(data, w.extmax_end, w.scal_end - w.extmax_end);
        }
        const StringRegionWrite region = EmitStringRegion(body, strings);
        if (region.hs_local < 0) return refuse("串区重发不可表达（位长越界）");
        WriteHandleStreamHead(body, hs_head, head, dst);

        if (src_r2000) {
            body.WriteHandleRef(5, 0);
            body.WriteHandleRef(4, 0);
            EmitTailRefs(body, tail, 0);
        } else if (src_2007) {
            EmitTailRefs(body, tail, 0);
        } else {
            body.WriteHandleRef(tail[0].code, tail[0].value);
            body.WriteHandleRef(4, 0);
            EmitTailRefs(body, tail, 1);
        }
        CopyTailPadding(body, data, hs_src_end, env, source == dst.version);
        std::string asm_why;
        NamedObjectFrame out;
        out.bytes = AssembleFrameChecked(body, region, dst.version, &asm_why);
        if (out.bytes.empty()) return refuse("装壳自证失败（" + asm_why + "）");
        out.status = NamedObjectStatus::kReencoded;
        out.raw_type_code = env.raw_type_code;
        out.canonical_type_code = env.canonical_type_code;
        out.own_handle = head.own.value;
        return out;
    }

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);
    WriteTvInline(body, w.printer);
    WriteTvInline(body, w.paper);
    body.CopyBitsFrom(data, w.paper_end, w.media_start - w.paper_end);
    WriteTvInline(body, w.media);
    body.CopyBitsFrom(data, w.media_end, w.window_end - w.media_end);
    if (dst.r2004_plus) {
        body.CopyBitsFrom(data, w.window_end, w.units_end - w.window_end);
    } else {

        body.WriteBD(0.0);
        body.WriteBD(1.0);
        body.WriteBD(w.drawing_units);
        body.WriteBD(0.0);
    }
    if (dst.r2004_plus) WriteTvInline(body, w.stylesheet);
    body.CopyBitsFrom(data, w.style_end, w.img_end0 - w.style_end);
    if (dst.r2004_plus) body.CopyBitsFrom(data, w.img_end0, w.shade_end - w.img_end0);
    WriteTvInline(body, w.layout_name);
    body.CopyBitsFrom(data, w.layout_end, w.extmax_end - w.layout_end);
    if (dst.r2004_plus) body.CopyBitsFrom(data, w.extmax_end, w.scal_end - w.extmax_end);
    const std::int64_t hs_local = body.BitPosition();
    WriteHandleStreamHead(body, hs_head, head, dst);

    if (dst.r2004_plus) {
        body.WriteHandleRef(tail[0].code, tail[0].value);
        EmitTailRefs(body, tail, 2);
    } else {

        EmitCommonTailSlots(body, tail, static_cast<std::size_t>(src_slots));
    }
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

NamedObjectFrame ReencodeLayoutFrame(std::span<const std::uint8_t> data, const FrameEnvelope& env,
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
        return ReencodeLayoutViaStringRegion(data, env, source, dst, head);

    LayoutWalk w;
    if (!WalkLayoutData(data, source, head, &w, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head, why);
    if (w.scal_end != env.hs)
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "数据区停点不闭合（末位未落句柄流起点）");

    const int src_slots = source == DwgVersion::kAc1015 ? 4 : 5;
    const int tail_count =
        src_slots + static_cast<int>(w.num_viewports > 0 ? w.num_viewports : 0);
    HandleStreamHead hs_head;
    std::vector<io::HandleReference> tail;
    std::int64_t hs_src_end = env.hs;
    std::string hs_why;
    if (!ReadHandleStreamTail(data, env.hs, source, head, tail_count, &hs_head, &tail,
                              &hs_src_end, &hs_why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head, hs_why);

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);

    body.CopyBitsFrom(data, head.body_start_bit, w.window_end - head.body_start_bit);
    if (!dst.r2004_plus) {
        body.WriteBD(0.0);
        body.WriteBD(1.0);
    }
    if (dst.r2004_plus) {

        body.WriteBD(1.0);
        body.WriteBD(w.paper_units);
    } else {

        body.WriteBD(w.drawing_units);
        body.WriteBD(0.0);
    }
    if (dst.r2004_plus) WriteTvInline(body, w.stylesheet);
    body.CopyBitsFrom(data, w.style_end, w.img_end0 - w.style_end);
    if (dst.r2004_plus) {
        body.WriteBS(0);
        body.WriteBS(0);
        body.WriteBS(0);
    }
    body.CopyBitsFrom(data, w.shade_end, w.extmax_end - w.shade_end);
    if (dst.r2004_plus) body.WriteBL(0);
    const std::int64_t hs_local = body.BitPosition();
    WriteHandleStreamHead(body, hs_head, head, dst);
    if (dst.r2004_plus) {
        body.WriteHandleRef(5, 0);
        EmitTailRefs(body, tail, 0);
    } else {

        EmitCommonTailSlots(body, tail, static_cast<std::size_t>(src_slots));
    }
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
