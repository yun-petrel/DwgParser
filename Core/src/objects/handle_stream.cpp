#include "dwg/core/objects/handle_stream.hpp"

#include <cstdint>
#include <string>

namespace dwg::core::objects {
namespace {

using io::BitReader;
using io::BitWriter;
using io::HandleReference;

constexpr std::uint32_t kMaxReactors = 10000u;

}

bool TryParseEntityHandleStream(std::span<const std::uint8_t> data, std::int64_t hs_start,
                                DwgVersion src_version, const CommonEntityData& common,
                                std::int64_t tail_end_bit, EntityHandleStreamCapture* out,
                                std::string* why) {
    const auto fail = [why](std::string message) {
        if (why != nullptr) *why = std::move(message);
        return false;
    };
    if (out == nullptr) return fail("输出为空");
    if (hs_start < 0) return fail("句柄流起点为负");
    if (tail_end_bit <= hs_start) return fail("句柄流区间为空或倒置");

    EntityHandleStreamCapture cap;
    cap.common = common;
    cap.tail_end_bit = tail_end_bit;
    const bool src_r2004_plus = IsR2004Plus(src_version);

    try {
        BitReader br(data);
        br.SeekBits(hs_start);

        if (common.ent_mode == 0) cap.owner = br.ReadHandle();
        const std::uint32_t reactors =
            common.num_reactors < kMaxReactors ? common.num_reactors : kMaxReactors;
        cap.reactors.reserve(reactors);
        for (std::uint32_t i = 0; i < reactors; ++i) cap.reactors.push_back(br.ReadHandle());

        if (!src_r2004_plus || !common.is_xdic_missing) {
            cap.has_xdic = true;
            cap.xdic = br.ReadHandle();
        }

        if (!src_r2004_plus && !common.no_links) {
            cap.has_links = true;
            cap.prev = br.ReadHandle();
            cap.next = br.ReadHandle();
        }
        cap.layer = br.ReadHandle();
        if (common.ltype_flags == 3) {
            cap.has_ltype = true;
            cap.ltype = br.ReadHandle();
        }
        if (IsR2007Plus(src_version)) {
            if (common.material_flags == 3) {
                cap.has_material = true;
                cap.material = br.ReadHandle();
            }
            if (common.shadow_flags == 3) {
                cap.has_shadow = true;
                cap.shadow = br.ReadHandle();
            }
        }
        if (common.plotstyle_flags == 3) {
            cap.has_plotstyle = true;
            cap.plotstyle = br.ReadHandle();
        }
        if (IsR2010Plus(src_version)) {
            if (common.has_full_visual_style) {
                cap.has_vs_full = true;
                cap.vs_full = br.ReadHandle();
            }
            if (common.has_face_visual_style) {
                cap.has_vs_face = true;
                cap.vs_face = br.ReadHandle();
            }
            if (common.has_edge_visual_style) {
                cap.has_vs_edge = true;
                cap.vs_edge = br.ReadHandle();
            }
        }
        cap.common_end_bit = br.BitPosition();
    } catch (const std::exception& ex) {
        return fail(std::string("句柄流解不动: ") + ex.what());
    }

    if (cap.common_end_bit > tail_end_bit)
        return fail("common-section past tail: common_end=" + std::to_string(cap.common_end_bit) +
                    " tail_end=" + std::to_string(tail_end_bit) +
                    " hs_start=" + std::to_string(hs_start));
    if (why != nullptr) why->clear();
    *out = std::move(cap);
    return true;
}

void WriteEntityHandleStream(BitWriter& w, std::span<const std::uint8_t> source,
                             const EntityHandleStreamCapture& cap, DwgVersion src_version,
                             const format::TargetShape& dst, HandleStreamLoss* loss) {
    const CommonEntityData& c = cap.common;

    if (c.ent_mode == 0) w.WriteHandleRef(cap.owner.code, cap.owner.value);

    for (const auto& r : cap.reactors) w.WriteHandleRef(r.code, r.value);

    if (dst.r2000) {

        if (cap.has_xdic && cap.xdic.code != 0)
            w.WriteHandleRef(cap.xdic.code, cap.xdic.value);
        else
            w.WriteHandleRef(3, 0);
    } else if (!c.is_xdic_missing) {

        if (cap.has_xdic)
            w.WriteHandleRef(cap.xdic.code, cap.xdic.value);
        else
            w.WriteHandleRef(3, 0);
    }

    if (dst.r2000) {
        if (!c.no_links) {
            if (cap.has_links) {
                w.WriteHandleRef(cap.prev.code, cap.prev.value);
                w.WriteHandleRef(cap.next.code, cap.next.value);
            } else {

                w.WriteHandleRef(4, 0);
                w.WriteHandleRef(4, 0);
            }
        }
    } else if (cap.has_links && loss != nullptr) {
        loss->prev_next_dropped = true;
    }

    w.WriteHandleRef(cap.layer.code, cap.layer.value);

    if (c.ltype_flags == 3) {
        if (cap.has_ltype)
            w.WriteHandleRef(cap.ltype.code, cap.ltype.value);
        else
            w.WriteHandleRef(5, 0);
    }

    if (dst.r2007_plus) {
        if (c.material_flags == 3) {
            if (cap.has_material)
                w.WriteHandleRef(cap.material.code, cap.material.value);
            else
                w.WriteHandleRef(5, 0);
        }
        if (c.shadow_flags == 3) {
            if (cap.has_shadow)
                w.WriteHandleRef(cap.shadow.code, cap.shadow.value);
            else
                w.WriteHandleRef(5, 0);
        }
    } else if ((cap.has_material || cap.has_shadow) && loss != nullptr) {
        loss->material_dropped = true;
    }

    if (c.plotstyle_flags == 3) {
        if (cap.has_plotstyle)
            w.WriteHandleRef(cap.plotstyle.code, cap.plotstyle.value);
        else
            w.WriteHandleRef(5, 0);
    }

    if (dst.r2010_plus) {
        if (c.has_full_visual_style) {
            if (cap.has_vs_full)
                w.WriteHandleRef(cap.vs_full.code, cap.vs_full.value);
            else
                w.WriteHandleRef(5, 0);
        }
        if (c.has_face_visual_style) {
            if (cap.has_vs_face)
                w.WriteHandleRef(cap.vs_face.code, cap.vs_face.value);
            else
                w.WriteHandleRef(5, 0);
        }
        if (c.has_edge_visual_style) {
            if (cap.has_vs_edge)
                w.WriteHandleRef(cap.vs_edge.code, cap.vs_edge.value);
            else
                w.WriteHandleRef(5, 0);
        }
    } else if ((cap.has_vs_full || cap.has_vs_face || cap.has_vs_edge) && loss != nullptr) {
        loss->visual_style_dropped = true;
    }

    const std::int64_t tail_bits = cap.tail_end_bit - cap.common_end_bit;
    if (tail_bits > 0) {
        w.CopyBitsFrom(source, cap.common_end_bit, tail_bits);
        if (loss != nullptr && src_version != dst.version) loss->tail_carried = true;
    }
}

}
