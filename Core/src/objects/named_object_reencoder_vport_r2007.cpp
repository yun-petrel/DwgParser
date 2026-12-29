#include "named_object_reencoder_internal.hpp"

#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/object_frame.hpp"

#include "edit_ops_strings.hpp"
#include "string_region_writer.hpp"

namespace dwg::core::objects {
namespace named_object_detail {

namespace {

struct VportCrossWalk {
    std::string name;
    bool xref_ref = true;
    std::int16_t xref_resolved = 0;
    bool xref_dep = false;
    std::int64_t numeric_start = 0;
    std::int64_t light_start = 0;
    std::int64_t after_light = 0;
    std::int64_t grid_start = 0;
    std::int64_t scalar_end = 0;
};

bool ReadVportCrossWalk(std::span<const std::uint8_t> data, const FrameEnvelope& env,
                        DwgVersion source, std::int64_t body_start_bit, VportCrossWalk* w,
                        std::string* why) {
    const auto fail = [why](std::string reason) {
        if (why != nullptr) *why = std::move(reason);
        return false;
    };
    const bool r2007 = IsR2007Plus(source);
    try {
        io::BitReader br(data);
        br.SeekBits(body_start_bit);
        if (!r2007) {
            w->name = br.ReadTV();
            if (w->name.empty()) return fail("VPORT 名字为空（位位置不符）");
            w->xref_ref = br.ReadB();
            w->xref_resolved = br.ReadBS();
            w->xref_dep = br.ReadB();
        } else {
            w->xref_resolved = br.ReadBS();
            w->xref_ref = true;
            w->xref_dep = w->xref_resolved == 256;
        }
        if (w->xref_resolved != 0 && w->xref_resolved != 256)
            return fail("VPORT xref_resolved 越界=" + std::to_string(w->xref_resolved));

        w->numeric_start = br.BitPosition();
        const double vsize = br.ReadBD();
        const double vwidth = br.ReadBD();
        const double cx = br.ReadRD();
        const double cy = br.ReadRD();
        const double target[3] = {br.ReadBD(), br.ReadBD(), br.ReadBD()};
        const double dir[3] = {br.ReadBD(), br.ReadBD(), br.ReadBD()};
        const double twist = br.ReadBD();
        const double lens = br.ReadBD();
        const double front = br.ReadBD();
        const double back = br.ReadBD();
        (void)br.ReadBits(4);
        (void)br.ReadRC();
        if (std::isnan(vsize) || std::isnan(vwidth) || std::isnan(cx) || std::isnan(cy) ||
            std::isnan(target[0]) || std::isnan(dir[0]) || std::isnan(twist) ||
            std::isnan(lens) || std::isnan(front) || std::isnan(back))
            return fail("VPORT 数值区前缀出现 NaN（坏帧）");
        w->light_start = br.BitPosition();

        if (r2007) {
            (void)br.ReadB();
            (void)br.ReadRC();
            (void)br.ReadBD();
            (void)br.ReadBD();
            (void)br.ReadBS();
            (void)br.ReadBL();
            const std::uint8_t flag = br.ReadRC();
            if (flag != 0) return fail("VPORT ambient 具名色（串区多枚，读侧判形不符）");
            w->after_light = br.BitPosition();
        } else {
            w->after_light = w->light_start;
        }

        (void)br.ReadRD(); (void)br.ReadRD();
        (void)br.ReadRD(); (void)br.ReadRD();
        (void)br.ReadB();
        (void)br.ReadBS();
        (void)br.ReadB();
        (void)br.ReadBB();
        (void)br.ReadB();
        (void)br.ReadRD(); (void)br.ReadRD();
        (void)br.ReadB();
        (void)br.ReadB();
        (void)br.ReadBS();
        (void)br.ReadBD();
        (void)br.ReadRD(); (void)br.ReadRD();
        (void)br.ReadRD(); (void)br.ReadRD();
        (void)br.ReadB();
        (void)br.ReadB();
        for (int i = 0; i < 9; ++i) (void)br.ReadBD();
        (void)br.ReadBD();
        (void)br.ReadBS();
        w->grid_start = br.BitPosition();
        if (r2007) {
            (void)br.ReadBS();
            (void)br.ReadBS();
        }
        w->scalar_end = br.BitPosition();

        if (!r2007) {
            const std::int64_t delta = env.hs - w->scalar_end;
            if (delta < 0 || delta > 8)
                return fail("数据区停点不闭合（尾段末距数据区锚 " + std::to_string(delta) + " 位）");
            return true;
        }
        StringRegionSpan span;
        std::string span_why;
        if (!TryReadStringRegionSpan(data, env.hs, &span, &span_why))
            return fail("集中串区定位失败（" + span_why + "）");
        if (!span.has_strings) return fail("R2007+ VPORT 无串页脚（has_strings=0）");
        if (w->scalar_end != span.stream_start)
            return fail("标量停点未恰落串区起点（Δ=" +
                        std::to_string(w->scalar_end - span.stream_start) + " 位）");
        std::vector<std::string> strings;
        std::int64_t end = 0;
        if (!ReadTuStrings(data, span.stream_start, span.footer_start, 1, &strings, &end, &span_why))
            return fail("串区单枚 TU 解不动（" + span_why + "）");
        if (end != span.footer_start)
            return fail("串区未被单枚 TU 恰好解释完（形制不符）");
        w->name = strings[0];
        if (w->name.empty()) return fail("VPORT 名字为空（串区无名字）");
        return true;
    } catch (const io::BitStreamError& ex) {
        return fail(std::string("数据区解不动（") + ex.what() + "）");
    }
}

void WriteVportR2007aLighting(io::BitWriter& body) {
    body.WriteB(true);
    body.WriteRC(1);
    body.WriteBD(0.0);
    body.WriteBD(0.0);
    body.WriteBS(0);
    body.WriteBL(0xC2333333u);
    body.WriteRC(0);
}

void WriteVportR2007aGrid(io::BitWriter& body) {
    body.WriteBS(3);
    body.WriteBS(5);
}

}

NamedObjectFrame ReencodeVportCrossR2007(std::span<const std::uint8_t> data,
                                         const FrameEnvelope& env, DwgVersion source,
                                         const format::TargetShape& dst,
                                         const ObjectHead& head) {
    const auto refuse = [&](const std::string& reason) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head, reason);
    };
    const bool src_r2007 = IsR2007Plus(source);

    VportCrossWalk w;
    std::string why;
    if (!ReadVportCrossWalk(data, env, source, head.body_start_bit, &w, &why))
        return refuse(why);
    if (dst.r2007_plus ? !TuCentralFits(w.name) : !TvInlineFits(w.name))
        return refuse("串超出 TV/TU 长度域");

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

    std::vector<io::HandleReference> down_rest;
    const std::vector<io::HandleReference>* out_rest = &rest;
    if (src_r2007 && !dst.r2007_plus) {
        std::vector<io::HandleReference> all_rest;
        io::BitReader hb2(data);
        hb2.SeekBits(env.hs);
        HandleStreamHead head2;
        std::int64_t tail_end = hs_src_end;
        try {
            ReadHandleStreamHead(hb2, source, head, &head2);
            const std::int64_t crc_bit = (env.frame_end - 2) * 8;
            while (hb2.BitPosition() + 8 <= crc_bit) {
                const std::int64_t pos = hb2.BitPosition();
                io::HandleReference ref;
                try {
                    ref = hb2.ReadHandle();
                } catch (const io::BitStreamError&) {
                    hb2.SeekBits(pos);
                    break;
                }
                if (hb2.BitPosition() > crc_bit) {
                    hb2.SeekBits(pos);
                    break;
                }
                all_rest.push_back(ref);
            }
            tail_end = hb2.BitPosition();
        } catch (const io::BitStreamError&) {
            all_rest.clear();
        }
        if (all_rest.size() == 6 && all_rest[0].code == 5 && all_rest[1].code == 4 &&
            all_rest[2].code == 5 && all_rest[3].code == 3 && all_rest[4].code == 5 &&
            all_rest[5].code == 5) {
            down_rest = {all_rest[0], all_rest[4], all_rest[5]};
            out_rest = &down_rest;
            hs_src_end = tail_end;
        }
    }

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);

    if (src_r2007 && dst.r2007_plus) {

        body.CopyBitsFrom(data, head.body_start_bit, w.scalar_end - head.body_start_bit);
    } else if (!src_r2007 && dst.r2007_plus) {
        body.WriteBS(w.xref_resolved);
        body.CopyBitsFrom(data, w.numeric_start, w.light_start - w.numeric_start);
        WriteVportR2007aLighting(body);
        body.CopyBitsFrom(data, w.light_start, w.scalar_end - w.light_start);
        WriteVportR2007aGrid(body);
    } else {

        WriteTvInline(body, w.name);
        body.WriteB(w.xref_ref);
        body.WriteBS(w.xref_resolved);
        body.WriteB(w.xref_dep);
        body.CopyBitsFrom(data, w.numeric_start, w.light_start - w.numeric_start);

        body.CopyBitsFrom(data, w.after_light, w.grid_start - w.after_light);
    }

    NamedObjectFrame out;
    out.raw_type_code = env.raw_type_code;
    out.canonical_type_code = env.canonical_type_code;
    out.own_handle = head.own.value;

    if (dst.r2007_plus) {
        const StringRegionWrite region = EmitStringRegion(body, {w.name});
        if (region.hs_local < 0) return refuse("串区重发不可表达（位长越界）");
        WriteHandleStreamHead(body, hs_head, head, dst);
        for (const auto& r : rest) body.WriteHandleRef(r.code, r.value);
        if (!src_r2007) {

            body.WriteHandleRef(4, 0);
            body.WriteHandleRef(5, 0);
            body.WriteHandleRef(3, 0);
        }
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
    for (const auto& r : *out_rest) body.WriteHandleRef(r.code, r.value);
    CopyTailPadding(body, data, hs_src_end, env, source == dst.version);

    out.status = NamedObjectStatus::kReencoded;
    out.bytes = AssembleFrame(body, hs_local, dst.version);
    return out;
}

}
}
