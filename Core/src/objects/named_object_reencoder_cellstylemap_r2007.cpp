#include "named_object_reencoder_internal.hpp"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/object_frame.hpp"

#include "edit_ops_strings.hpp"
#include "string_region_writer.hpp"

namespace dwg::core::objects {
namespace named_object_detail {

namespace {

constexpr std::int32_t kMaxCsmReactors = 8;
constexpr std::int32_t kMaxCsmCells = 64;
constexpr std::int32_t kMaxCsmBorders = 6;

struct BitSegment {
    std::int64_t start = 0;
    std::int64_t end = 0;
};

struct StringSlot {
    std::string value;
    bool carrier = false;
    bool nonempty = false;
};

struct CsmCrossWalk {
    std::vector<BitSegment> segs;
    std::vector<StringSlot> strings;
    std::int64_t scalar_end = 0;
};

bool ReadCsmCrossWalk(std::span<const std::uint8_t> data, const FrameEnvelope& env,
                      DwgVersion source, std::int64_t body_start, CsmCrossWalk* w,
                      std::string* why) {
    const auto fail = [why](std::string reason) {
        if (why != nullptr) *why = std::move(reason);
        return false;
    };
    const bool central = IsR2007Plus(source);
    w->segs.clear();
    w->strings.clear();
    try {
        io::BitReader br(data);
        br.SeekBits(body_start);
        std::int64_t seg_start = br.BitPosition();

        const auto take_inline = [&](std::string* out, bool carrier, bool nonempty = false) {
            const std::int64_t at = br.BitPosition();
            *out = br.ReadTV();
            w->segs.push_back({seg_start, at});
            w->strings.push_back({*out, carrier, nonempty});
            seg_start = br.BitPosition();
        };
        const auto take_pool = [&](bool nonempty = false) {
            const std::int64_t at = br.BitPosition();
            w->segs.push_back({seg_start, at});
            w->strings.push_back({std::string{}, true, nonempty});
            seg_start = at;
        };

        const std::int32_t num_cells = br.ReadBL();
        if (num_cells < 0 || num_cells > kMaxCsmCells)
            return fail("num_cells 越界=" + std::to_string(num_cells));

        const auto read_cmc = [&]() -> bool {
            (void)br.ReadBS();
            (void)br.ReadBL();
            const std::int32_t flag = br.ReadRC();
            if (flag < 4) {
                if (central && (flag & 3) != 0)
                    return fail("R2007+ CMC 带色名/色簿串（串位未定谱）");
                for (int bit = 0; bit < 2; ++bit) {
                    if ((flag & (1 << bit)) == 0) continue;
                    std::string color_name;
                    take_inline(&color_name, false);
                }
            }
            return true;
        };

        for (std::int32_t c = 0; c < num_cells; ++c) {
            (void)br.ReadBL();
            const std::int32_t data_flags = br.ReadBS();
            if (data_flags < 0)
                return fail("data_flags 负值=" + std::to_string(data_flags));
            if (data_flags != 0) {
                (void)br.ReadBL();
                (void)br.ReadBL();
                if (!read_cmc()) return false;
                (void)br.ReadBL();
                (void)br.ReadBL();
                (void)br.ReadBL();
                (void)br.ReadBL();
                (void)br.ReadBL();
                if (central) {
                    take_pool();
                } else {
                    std::string vf;
                    take_inline(&vf, true);
                }
                (void)br.ReadBD();
                (void)br.ReadBD();
                (void)br.ReadBL();
                if (!read_cmc()) return false;
                (void)br.ReadBD();
                const std::int32_t margin_flags = br.ReadBS();
                if (margin_flags < 0) return fail("margin_flags 负值");
                for (int m = 0; m < 6 && margin_flags != 0; ++m) (void)br.ReadBD();
                const std::int32_t num_borders = br.ReadBL();
                if (num_borders < 0 || num_borders > kMaxCsmBorders)
                    return fail("num_borders 越界=" + std::to_string(num_borders));
                for (std::int32_t b = 0; b < num_borders; ++b) {
                    const std::int32_t mask = br.ReadBL();
                    if (mask < 0) return fail("border mask 负值");
                    if (mask == 0) continue;
                    (void)br.ReadBL();
                    (void)br.ReadBL();
                    if (!read_cmc()) return false;
                    (void)br.ReadBL();
                    (void)br.ReadBL();
                    (void)br.ReadBD();
                }
            }
            (void)br.ReadBL();
            (void)br.ReadBL();
            std::string name;
            if (central) {
                take_pool(true);
            } else {
                take_inline(&name, true, true);
                if (name.empty()) return fail("pre-R2007 格名为空（读侧同判整条放弃）");
            }
        }

        w->scalar_end = br.BitPosition();
        w->segs.push_back({seg_start, w->scalar_end});

        if (!central) {
            if (w->scalar_end != env.hs)
                return fail("数据区停点不闭合（末位未落句柄流起点）");
            return true;
        }

        StringRegionSpan span;
        std::string span_why;
        if (!TryReadStringRegionSpan(data, env.hs, &span, &span_why))
            return fail("集中串区定位失败（" + span_why + "）");
        std::size_t carrier_slots = 0;
        for (const auto& s : w->strings)
            if (s.carrier) ++carrier_slots;
        if (!span.has_strings) {
            if (carrier_slots != 0) return fail("R2007+ 有承载串却无串页脚（has_strings=0）");
            if (w->scalar_end != env.hs) return fail("无串区但标量停点未落句柄流起点");
            return true;
        }
        if (w->scalar_end != span.stream_start)
            return fail("标量停点未恰落串区起点（Δ=" +
                        std::to_string(w->scalar_end - span.stream_start) + " 位）");
        std::vector<std::string> pool;
        std::int64_t end = 0;
        if (!ReadTuStrings(data, span.stream_start, span.footer_start, carrier_slots, &pool,
                           &end, &span_why))
            return fail("串池枚数不闭合（名义 " + std::to_string(carrier_slots) + " 枚：" +
                        span_why + "）");
        std::size_t i = 0;
        for (auto& s : w->strings) {
            if (s.carrier) s.value = std::move(pool[i++]);
        }
        return true;
    } catch (const io::BitStreamError& ex) {
        return fail(std::string("数据区解不动（") + ex.what() + "）");
    }
}

}

NamedObjectFrame ReencodeCellStyleMapCrossR2007(std::span<const std::uint8_t> data,
                                                 const FrameEnvelope& env, DwgVersion source,
                                                 const format::TargetShape& dst,
                                                 const ObjectHead& head) {
    const auto refuse = [&](const std::string& reason) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head, reason);
    };
    const bool dst_r2007 = dst.r2007_plus;

    CsmCrossWalk w;
    std::string why;
    if (!ReadCsmCrossWalk(data, env, source, head.body_start_bit, &w, &why)) return refuse(why);

    if (IsR2007Plus(source) != dst_r2007) {
        for (const auto& s : w.strings)
            if (!s.carrier) return refuse("CMC 色名串跨 R2007 界位形未定谱（不硬搬）");
    }

    for (const auto& s : w.strings) {
        const bool to_pool = dst_r2007 && s.carrier;
        if (to_pool) {
            if (!TuCentralFits(s.value)) return refuse("串超出 TU 长度域");
        } else {
            if (!TvInlineFits(s.value)) return refuse("串超出 TV 长度域");
            if (s.nonempty && s.value.empty())
                return refuse("格名为空（pre-R2007 目标上读侧整帧放弃，不交死帧）");
        }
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

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);

    for (std::size_t i = 0; i < w.strings.size(); ++i) {
        const BitSegment& seg = w.segs[i];
        if (seg.end > seg.start) body.CopyBitsFrom(data, seg.start, seg.end - seg.start);
        const StringSlot& s = w.strings[i];
        if (s.carrier && dst_r2007) continue;
        WriteTvInline(body, s.value);
    }
    const BitSegment& last = w.segs.back();
    if (last.end > last.start) body.CopyBitsFrom(data, last.start, last.end - last.start);

    NamedObjectFrame out;
    out.raw_type_code = env.raw_type_code;
    out.canonical_type_code = env.canonical_type_code;
    out.own_handle = head.own.value;

    if (dst_r2007) {
        std::vector<std::string> pool;
        for (const auto& s : w.strings)
            if (s.carrier) pool.push_back(s.value);
        const StringRegionWrite region = EmitStringRegion(body, pool);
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
