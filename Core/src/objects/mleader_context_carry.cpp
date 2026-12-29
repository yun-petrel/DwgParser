#include "dwg/core/objects/mleader_context_carry.hpp"

#include <cmath>
#include <string>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/model/entities/mleader_context_capture.hpp"
#include "dwg/core/version.hpp"
#include "reader/entity_reader_families.hpp"

namespace dwg::core {
namespace {

using IoBitWriter = io::BitWriter;

bool TryReadMs(std::span<const std::uint8_t> data, std::size_t pos,
               std::size_t& consumed, std::uint32_t& value) {
    std::uint32_t result = 0;
    std::size_t p = pos;
    for (int shift = 0; shift <= 15; shift += 15) {
        if (p + 2 > data.size()) return false;
        const std::uint16_t w = static_cast<std::uint16_t>(data[p] | (data[p + 1] << 8));
        p += 2;
        if ((w & 0x8000) == 0) {
            result |= static_cast<std::uint32_t>(w) << shift;
            value = result;
            consumed = p - pos;
            return true;
        }
        result |= static_cast<std::uint32_t>(w & 0x7FFF) << shift;
    }
    value = result;
    consumed = p - pos;
    return true;
}

bool TryReadUmc(std::span<const std::uint8_t> data, std::size_t pos,
                std::size_t& consumed, std::uint64_t& value) {
    std::uint64_t result = 0;
    std::size_t p = pos;
    for (int shift = 0; shift < 64; shift += 7) {
        if (p >= data.size()) return false;
        const std::uint8_t b = data[p++];
        result |= static_cast<std::uint64_t>(b & 0x7F) << shift;
        if ((b & 0x80) == 0) {
            value = result;
            consumed = p - pos;
            return true;
        }
    }
    value = result;
    consumed = p - pos;
    return true;
}

bool MlCtxEmitVec3(IoBitWriter& w, std::span<const std::uint8_t> src, MlCtxBitRange a,
                   MlCtxVec v, std::int64_t& cur) {
    if (a.start < cur || a.end <= a.start) return false;
    w.CopyBitsFrom(src, cur, a.start - cur);
    io::BitReader br(src);
    br.SeekBits(a.start);
    for (int i = 0; i < 3; ++i) {
        const std::int64_t p0 = br.BitPosition();
        const std::uint8_t code = br.ReadBB();
        double sv = 0.0;
        switch (code) {
            case 0: sv = br.ReadRD(); break;
            case 1: sv = 1.0; break;
            case 2: sv = 0.0; break;
            default: return false;
        }
        const std::int64_t p1 = br.BitPosition();
        const double nv = i == 0 ? v.x : i == 1 ? v.y : v.z;
        if (nv == sv) {
            w.CopyBitsFrom(src, p0, p1 - p0);
        } else if (std::isfinite(nv)) {
            w.WriteBB(0);
            w.WriteRD(nv);
        } else {
            return false;
        }
    }
    if (br.BitPosition() != a.end) return false;
    cur = a.end;
    return true;
}

bool MlCtxEmitBd(IoBitWriter& w, std::span<const std::uint8_t> src, MlCtxBitRange a,
                 double nv, std::int64_t& cur) {
    if (a.start < cur || a.end <= a.start) return false;
    w.CopyBitsFrom(src, cur, a.start - cur);
    io::BitReader br(src);
    br.SeekBits(a.start);
    const std::int64_t p0 = br.BitPosition();
    const std::uint8_t code = br.ReadBB();
    double sv = 0.0;
    switch (code) {
        case 0: sv = br.ReadRD(); break;
        case 1: sv = 1.0; break;
        case 2: sv = 0.0; break;
        default: return false;
    }
    const std::int64_t p1 = br.BitPosition();
    if (p1 != a.end) return false;
    if (nv == sv) {
        w.CopyBitsFrom(src, p0, p1 - p0);
    } else if (std::isfinite(nv)) {
        w.WriteBB(0);
        w.WriteRD(nv);
    } else {
        return false;
    }
    cur = a.end;
    return true;
}

void EmitMlCtxRootsRegion(IoBitWriter& body, std::span<const std::uint8_t> src,
                           std::int64_t region_start, std::int64_t region_end,
                           const MLeaderObjectContextDataCapture& cap) {
    if (region_end <= region_start) return;
    io::BitWriter tmp;
    std::int64_t cur = region_start;
    bool ok = true;
    for (const auto& root : cap.roots) {
        if (!ok) break;
        if (root.has_last_leader_line_point)
            ok = MlCtxEmitVec3(tmp, src, root.last_pt_anchor, root.last_leader_line_point, cur);
        if (ok && root.has_dogleg)
            ok = MlCtxEmitVec3(tmp, src, root.dogleg_vec_anchor, root.dogleg_vector, cur);
        if (ok) ok = MlCtxEmitBd(tmp, src, root.dogleg_length_anchor, root.dogleg_length, cur);
        for (const auto& line : root.lines) {
            if (!ok) break;
            if (line.point_anchors.size() != line.points.size()) {
                ok = false;
                break;
            }
            for (std::size_t i = 0; ok && i < line.points.size(); ++i) {
                ok = MlCtxEmitVec3(tmp, src, line.point_anchors[i], line.points[i], cur);
            }
            if (ok) ok = MlCtxEmitBd(tmp, src, line.arrow_size_anchor, line.arrow_size, cur);
        }
    }
    if (ok && cur <= region_end) {
        tmp.CopyBitsFrom(src, cur, region_end - cur);
        const std::int64_t bits = tmp.BitPosition();
        auto bytes = tmp.Take();
        body.CopyBitsFrom(bytes, 0, bits);
        return;
    }

    body.CopyBitsFrom(src, region_start, region_end - region_start);
}

void EmitMlCtxContentBase(IoBitWriter& body, std::span<const std::uint8_t> src,
                          std::int64_t start, std::int64_t end, MlCtxVec v) {
    io::BitWriter tmp;
    std::int64_t cur = start;
    if (MlCtxEmitVec3(tmp, src, MlCtxBitRange{start, end}, v, cur) && cur == end) {
        const std::int64_t bits = tmp.BitPosition();
        auto bytes = tmp.Take();
        body.CopyBitsFrom(bytes, 0, bits);
        return;
    }
    body.CopyBitsFrom(src, start, end - start);
}

}

void MLeaderObjectContextDataCapture::ApplyTransform(const Matrix2d& m) {
    const auto affine = [&m](MlCtxVec p) {
        const Vec3 q = m.Apply(Vec3{p.x, p.y, p.z});
        return MlCtxVec{q.x, q.y, q.z};
    };
    const auto direction = [&m](MlCtxVec v) {
        const Vec3 q = m.ApplyVector(Vec3{v.x, v.y, v.z});
        return MlCtxVec{q.x, q.y, q.z};
    };
    const double s = m.AverageScale();
    const double rot = m.RotationAngle();
    for (auto& root : roots) {
        if (root.has_last_leader_line_point)
            root.last_leader_line_point = affine(root.last_leader_line_point);
        if (root.has_dogleg) root.dogleg_vector = direction(root.dogleg_vector);
        root.dogleg_length *= s;
        for (auto& line : root.lines) {
            for (auto& p : line.points) p = affine(p);
            if (line.arrow_size_anchor.start >= 0) line.arrow_size *= s;
        }
    }
    content_base = affine(content_base);
    text_normal_value = direction(text_normal_value);
    text_location_value = affine(text_location_value);
    text_direction_value = direction(text_direction_value);
    text_rotation += rot;
    if (std::isfinite(text_height)) text_height *= s;
    if (std::isfinite(arrow_size)) arrow_size *= s;
    if (std::isfinite(landing_gap)) landing_gap *= s;
    if (std::isfinite(text_boundary_width)) text_boundary_width *= s;
    if (std::isfinite(text_boundary_height)) text_boundary_height *= s;
    base_point_value = affine(base_point_value);
    base_direction_value = direction(base_direction_value);
    base_vertical_value = direction(base_vertical_value);
    model_edited = true;
}

MLeaderContextCarryResult CarryMLeaderObjectContextFrame(
    std::span<const std::uint8_t> stream, std::size_t frame_start,
    const MLeaderObjectContextDataCapture& cap, DwgVersion version) {
    MLeaderContextCarryResult r;
    auto fail = [&r](const char* why) {
        r.why = why;
        r.carried = false;
        return r;
    };

    if (!IsR2010Plus(version)) return fail("射程外（仅 R2010+ 源）");

    std::size_t ms_len = 0;
    std::uint32_t size = 0;
    if (!TryReadMs(stream, frame_start, ms_len, size) || size == 0)
        return fail("信封 MS 解不出");
    std::size_t pos = frame_start + ms_len;
    std::uint64_t umc = 0;
    std::size_t umc_len = 0;
    if (!TryReadUmc(stream, pos, umc_len, umc)) return fail("信封 UMC 解不出");
    pos += umc_len;
    io::BitReader type_reader(stream, pos);
    const std::int16_t type = type_reader.ReadBOT();
    const std::int64_t carry_start = type_reader.BitPosition();
    const std::size_t crc_pos = frame_start + ms_len + umc_len + size + 2;
    if (crc_pos > stream.size() || crc_pos < frame_start + 2) return fail("帧界越缓冲");
    const std::int64_t frame_end_bits = static_cast<std::int64_t>(crc_pos - 2) * 8;

    if (cap.scalar_block.start < 0 || cap.scalar_block.end <= cap.scalar_block.start)
        return fail("标量块锚不健全");
    if (cap.text_height_bits != 66 || cap.arrow_size_bits != 66 || cap.landing_gap_bits != 66)
        return fail("标量位宽非一般档");
    if (cap.context_scale.start < 0 || cap.context_scale.end <= cap.context_scale.start)
        return fail("context_scale 锚不健全");
    const std::int64_t cs_bits = cap.context_scale.end - cap.context_scale.start;
    if (cs_bits != 2 && cs_bits != 66) return fail("context_scale 位宽非 2/66");

    const std::int64_t hs = carry_start + cap.source_data_bits;
    const std::int64_t data_end = hs;
    if (hs <= carry_start || hs > frame_end_bits) return fail("帧界（hs 越界）");

    const std::int64_t cs_s = cap.context_scale.start;
    const std::int64_t cs_e = cs_s + cs_bits;
    const std::int64_t th_s = cap.scalar_block.start;
    const std::int64_t th_e = th_s + cap.text_height_bits;
    const std::int64_t ar_s = th_e;
    const std::int64_t ar_e = ar_s + cap.arrow_size_bits;
    const std::int64_t lg_s = ar_e;
    const std::int64_t lg_e = lg_s + cap.landing_gap_bits;

    const auto& tn = cap.text_normal;
    const auto& tloc = cap.text_location;
    const auto& tdir = cap.text_direction;
    const auto& trot = cap.text_rotation_range;
    const auto& tw = cap.text_boundary_width_range;
    const auto& tbh = cap.text_boundary_height_range;
    const auto& tls = cap.line_spacing_factor_range;
    const auto& bgs = cap.background_scale_range;
    const auto& bgt = cap.background_transparency_range;
    const auto& bp = cap.base_point;
    const auto& bd = cap.base_direction;
    const auto& bv = cap.base_vertical;
    const auto& tta = cap.text_top_attachment;
    const auto& ttb = cap.text_bottom_attachment;

    if (th_s < carry_start || lg_e > data_end) return fail("标量锚越数据区");
    if (cs_s < carry_start || cs_e > th_s) return fail("context_scale 锚越界");

    io::BitReader head(stream);
    head.SeekBits(carry_start);
    (void)head.ReadHandle();
    if (!objects::families::SkipEed(head)) return fail("EED 链解不动");
    if (head.ReadBL() < 0) return fail("num_reactors 负");
    const std::int64_t patch = head.BitPosition();
    if (patch < carry_start || patch >= th_s) return fail("公共头增量位越界");

    std::int64_t src_win = patch;
    if (IsR2004Plus(version)) ++src_win;
    if (static_cast<std::uint16_t>(version) >= static_cast<std::uint16_t>(DwgVersion::kAc1027))
        ++src_win;
    if (cs_s < src_win || cs_e > th_s) return fail("context_scale 锚不在类型字段之后");

    if (bp.start < 0 || bp.end <= bp.start || bd.start < bp.end || bd.end <= bd.start ||
        bv.start < bd.end || bv.end <= bv.start || tta.start < bv.end || tta.end <= tta.start ||
        ttb.start < tta.end || ttb.end <= ttb.start || ttb.end > data_end)
        return fail("尾部锚越界");
    if (tn.start < 0 || tn.end <= tn.start || tloc.start < tn.end || tloc.end <= tloc.start ||
        tdir.start < tloc.end || tdir.end <= tdir.start || trot.start < tdir.end ||
        trot.end <= trot.start || tw.start < trot.end || tw.end <= tw.start ||
        tbh.start < tw.end || tbh.end <= tbh.start || tls.start < tbh.end ||
        tls.end <= tls.start || tls.end > bp.start)
        return fail("文本支几何锚越界");
    if (cap.line_spacing_style_range.start < tls.end ||
        cap.line_spacing_style_range.end <= cap.line_spacing_style_range.start ||
        cap.text_alignment_point_range.start < cap.line_spacing_style_range.end ||
        cap.text_alignment_point_range.end <= cap.text_alignment_point_range.start ||
        cap.flow_direction_range.start < cap.text_alignment_point_range.end ||
        cap.flow_direction_range.end <= cap.flow_direction_range.start ||
        bgs.start < cap.flow_direction_range.end || bgs.end <= bgs.start ||
        bgt.start < bgs.end || bgt.end <= bgt.start || cap.background_fill.start < bgt.end ||
        cap.background_fill.end <= cap.background_fill.start ||
        cap.background_mask_fill.start < cap.background_fill.end ||
        cap.background_mask_fill.end <= cap.background_mask_fill.start ||
        cap.background_mask_fill.end > bp.start)
        return fail("背景/文本流锚越界");
    if (cap.column_type_range.start < cap.background_mask_fill.end ||
        cap.column_type_range.end <= cap.column_type_range.start ||
        cap.text_height_auto.start < cap.column_type_range.end ||
        cap.text_height_auto.end <= cap.text_height_auto.start ||
        cap.column_width_range.start < cap.text_height_auto.end ||
        cap.column_width_range.end <= cap.column_width_range.start ||
        cap.column_gutter_range.start < cap.column_width_range.end ||
        cap.column_gutter_range.end <= cap.column_gutter_range.start ||
        cap.column_flow_reversed_range.start < cap.column_gutter_range.end ||
        cap.column_flow_reversed_range.end <= cap.column_flow_reversed_range.start ||
        cap.word_break_range.start < cap.column_flow_reversed_range.end ||
        cap.word_break_range.end <= cap.word_break_range.start ||
        cap.column_sizes_range.start < cap.column_flow_reversed_range.end ||
        cap.column_sizes_range.end <= cap.column_sizes_range.start ||
        cap.column_sizes_range.end > cap.word_break_range.start ||
        cap.unknown_tail.start < cap.word_break_range.end ||
        cap.unknown_tail.end <= cap.unknown_tail.start || cap.unknown_tail.end > bp.start)
        return fail("列块锚越界");

    io::BitWriter body;
    body.CopyBitsFrom(stream, static_cast<std::int64_t>(frame_start) * 8,
                      carry_start - static_cast<std::int64_t>(frame_start) * 8);
    body.CopyBitsFrom(stream, carry_start, patch - carry_start);
    body.CopyBitsFrom(stream, patch, src_win - patch);
    EmitMlCtxRootsRegion(body, stream, src_win, cs_s, cap);
    body.WriteBD(cap.context_scale_value);
    EmitMlCtxContentBase(body, stream, cs_e, th_s, cap.content_base);
    body.WriteBD(cap.text_height);
    if (ar_s > th_e) body.CopyBitsFrom(stream, th_e, ar_s - th_e);
    body.WriteBD(cap.arrow_size);
    if (lg_s > ar_e) body.CopyBitsFrom(stream, ar_e, lg_s - ar_e);
    body.WriteBD(cap.landing_gap);
    body.CopyBitsFrom(stream, lg_e, cap.text_left.start - lg_e);
    body.WriteBS(cap.text_left_value);
    body.CopyBitsFrom(stream, cap.text_left.end, cap.text_right.start - cap.text_left.end);
    body.WriteBS(cap.text_right_value);
    body.CopyBitsFrom(stream, cap.text_right.end, cap.text_angle_type.start - cap.text_right.end);
    body.WriteBS(cap.text_angle_type_value);
    body.CopyBitsFrom(stream, cap.text_angle_type.end,
                      cap.text_alignment.start - cap.text_angle_type.end);
    body.WriteBS(cap.text_alignment_value);
    body.CopyBitsFrom(stream, cap.text_alignment.end, tn.start - cap.text_alignment.end);
    body.WriteBD(cap.text_normal_value.x);
    body.WriteBD(cap.text_normal_value.y);
    body.WriteBD(cap.text_normal_value.z);
    body.CopyBitsFrom(stream, tn.end, tloc.start - tn.end);
    body.WriteBD(cap.text_location_value.x);
    body.WriteBD(cap.text_location_value.y);
    body.WriteBD(cap.text_location_value.z);
    body.CopyBitsFrom(stream, tloc.end, tdir.start - tloc.end);
    body.WriteBD(cap.text_direction_value.x);
    body.WriteBD(cap.text_direction_value.y);
    body.WriteBD(cap.text_direction_value.z);
    body.CopyBitsFrom(stream, tdir.end, trot.start - tdir.end);
    body.WriteBD(cap.text_rotation);
    body.CopyBitsFrom(stream, trot.end, tw.start - trot.end);
    body.WriteBD(cap.text_boundary_width);
    body.CopyBitsFrom(stream, tw.end, tbh.start - tw.end);
    body.WriteBD(cap.text_boundary_height);
    body.CopyBitsFrom(stream, tbh.end, tls.start - tbh.end);
    body.WriteBD(cap.line_spacing_factor);
    body.CopyBitsFrom(stream, tls.end, cap.line_spacing_style_range.start - tls.end);
    body.WriteBS(cap.line_spacing_style);
    body.CopyBitsFrom(stream, cap.line_spacing_style_range.end,
                      cap.text_alignment_point_range.start - cap.line_spacing_style_range.end);
    body.WriteBS(cap.text_alignment_point);
    body.CopyBitsFrom(stream, cap.text_alignment_point_range.end,
                      cap.flow_direction_range.start - cap.text_alignment_point_range.end);
    body.WriteBS(cap.flow_direction);
    body.CopyBitsFrom(stream, cap.flow_direction_range.end, bgs.start - cap.flow_direction_range.end);
    body.WriteBD(cap.background_scale);
    body.CopyBitsFrom(stream, bgs.end, bgt.start - bgs.end);
    body.WriteBL(static_cast<std::uint32_t>(cap.background_transparency));
    body.CopyBitsFrom(stream, bgt.end, cap.background_fill.start - bgt.end);
    body.WriteB(cap.background_fill_enabled);
    body.CopyBitsFrom(stream, cap.background_fill.end, cap.background_mask_fill.start - cap.background_fill.end);
    body.WriteB(cap.background_mask_fill_on);
    body.CopyBitsFrom(stream, cap.background_mask_fill.end, cap.column_type_range.start - cap.background_mask_fill.end);
    body.WriteBS(cap.column_type);
    body.CopyBitsFrom(stream, cap.column_type_range.end, cap.text_height_auto.start - cap.column_type_range.end);
    body.WriteB(cap.text_height_automatic);
    body.CopyBitsFrom(stream, cap.text_height_auto.end, cap.column_width_range.start - cap.text_height_auto.end);
    body.WriteBD(cap.column_width);
    body.CopyBitsFrom(stream, cap.column_width_range.end, cap.column_gutter_range.start - cap.column_width_range.end);
    body.WriteBD(cap.column_gutter);
    body.CopyBitsFrom(stream, cap.column_gutter_range.end, cap.column_flow_reversed_range.start - cap.column_gutter_range.end);
    body.WriteB(cap.column_flow_reversed);
    body.CopyBitsFrom(stream, cap.column_flow_reversed_range.end, cap.column_sizes_range.start - cap.column_flow_reversed_range.end);
    body.WriteBL(static_cast<std::uint32_t>(cap.column_sizes.size()));
    for (double v : cap.column_sizes) body.WriteBD(v);
    body.CopyBitsFrom(stream, cap.column_sizes_range.end, cap.word_break_range.start - cap.column_sizes_range.end);
    body.WriteB(cap.word_break);
    body.CopyBitsFrom(stream, cap.word_break_range.end, cap.unknown_tail.start - cap.word_break_range.end);
    body.WriteB(cap.unknown_tail_bit);
    body.CopyBitsFrom(stream, cap.unknown_tail.end, bp.start - cap.unknown_tail.end);
    body.WriteBD(cap.base_point_value.x);
    body.WriteBD(cap.base_point_value.y);
    body.WriteBD(cap.base_point_value.z);
    body.CopyBitsFrom(stream, bp.end, bd.start - bp.end);
    body.WriteBD(cap.base_direction_value.x);
    body.WriteBD(cap.base_direction_value.y);
    body.WriteBD(cap.base_direction_value.z);
    body.CopyBitsFrom(stream, bd.end, bv.start - bd.end);
    body.WriteBD(cap.base_vertical_value.x);
    body.WriteBD(cap.base_vertical_value.y);
    body.WriteBD(cap.base_vertical_value.z);
    body.CopyBitsFrom(stream, bv.end, tta.start - bv.end);
    body.WriteBS(cap.text_top_attachment_value);
    body.CopyBitsFrom(stream, tta.end, ttb.start - tta.end);
    body.WriteBS(cap.text_bottom_attachment_value);

    body.CopyBitsFrom(stream, ttb.end, data_end - ttb.end);

    body.CopyBitsFrom(stream, hs, frame_end_bits - hs);
    body.AlignByte();
    body.WriteCrc16DwgFrom(0);

    r.frame = body.Take();
    r.carried = true;
    r.why.clear();
    return r;
}

}
