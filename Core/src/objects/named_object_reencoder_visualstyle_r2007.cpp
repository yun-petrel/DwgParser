#include "named_object_reencoder_internal.hpp"

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/object_head_eed_down.hpp"

#include "string_region_writer.hpp"

namespace dwg::core::objects {
namespace named_object_detail {

namespace {

constexpr double kMaxBdReasonable = 1e12;

struct VsCmc {
    std::int32_t index = 0;
    std::uint32_t rgb = 0;
    std::uint8_t flag = 0;
    bool has_names = false;
};

struct VsValues {
    std::int32_t style_type = 0;
    std::int32_t face_lighting_model = 0;
    std::int32_t face_lighting_quality = 0;
    std::int32_t face_color_mode = 0;
    double face_opacity = 0.0;
    double face_specular = 0.0;
    VsCmc cmc[5];
    std::int32_t face_modifier = 0;
    std::int32_t edge_model = 0;
    std::int32_t edge_style = 0;
    std::int32_t edge_obscured_ltype = 0;
    std::int32_t edge_intersection_ltype = 0;
    double edge_crease_angle = 0.0;
    std::int32_t edge_modifier = 0;
    double edge_opacity = 0.0;
    std::int32_t edge_width = 0;
    std::int32_t edge_overhang = 0;
    std::int32_t edge_jitter = 0;
    std::int32_t edge_silhouette_width = 0;
    std::int32_t edge_halo_gap = 0;
    std::int32_t edge_isolines = 0;
    bool edge_do_hide_precision = false;
    std::int32_t edge_style_apply = 0;
    std::int32_t display_settings = 0;
    std::int32_t display_brightness_bl = 0;
    double display_brightness_bd = 0.0;
    bool brightness_is_bd = false;
    std::int32_t display_shadow_type = 0;
    double bd45 = 0.0;
    bool has_bd45 = false;
    bool internal_only = false;
    std::string desc;
};

constexpr std::int32_t kFaceMono = 0;
constexpr std::int32_t kEdgeIntersection = 1;
constexpr std::int32_t kEdgeObscured = 2;
constexpr std::int32_t kEdgeColor = 3;
constexpr std::int32_t kEdgeSilhouette = 4;

bool ReadGuardedBd(io::BitReader& br, double* out) {
    *out = br.ReadBD();
    return std::isfinite(*out) && std::abs(*out) <= kMaxBdReasonable;
}

bool DecodeCmc(io::BitReader& br, bool bare, VsCmc* out, std::string* why) {
    try {
        const std::int32_t idx = br.ReadBS();
        if (bare) {
            if (idx < 0 || idx > 257) {
                *why = "AC1015 CMC 索引越界=" + std::to_string(idx);
                return false;
            }
            out->index = 0;
            out->rgb = CmcRgbForBareIndex(idx);
            out->flag = 0;
            out->has_names = false;
            return true;
        }
        out->index = idx;
        out->rgb = static_cast<std::uint32_t>(br.ReadBL());
        out->flag = br.ReadRC();
        if ((out->rgb >> 24) < 0xC0 || (out->rgb >> 24) > 0xC8) {
            *why = "CMC rgb 高位段非法";
            return false;
        }
        if (out->flag < 4) {
            if ((out->flag & 1) != 0) {
                (void)br.ReadTV();
                out->has_names = true;
            }
            if ((out->flag & 2) != 0) {
                (void)br.ReadTV();
                out->has_names = true;
            }
        }
        return true;
    } catch (const io::BitStreamError& ex) {
        *why = std::string("CMC 解不动（") + ex.what() + "）";
        return false;
    }
}

bool DecodePreField30(io::BitReader& br, bool bare, VsValues* v, std::string* why) {
    try {
        v->style_type = br.ReadBL();
        if (v->style_type < 0 || v->style_type > 27) {
            *why = "style_type 越界=" + std::to_string(v->style_type);
            return false;
        }
        v->face_lighting_model = br.ReadBL();
        v->face_lighting_quality = br.ReadBL();
        v->face_color_mode = br.ReadBL();
        if (!ReadGuardedBd(br, &v->face_opacity) ||
            !ReadGuardedBd(br, &v->face_specular)) {
            *why = "face_opacity/face_specular 非法（NaN/Inf/越界）";
            return false;
        }
        if (!DecodeCmc(br, bare, &v->cmc[kFaceMono], why)) return false;
        v->face_modifier = br.ReadBL();
        v->edge_model = br.ReadBL();
        v->edge_style = br.ReadBL();
        if (!DecodeCmc(br, bare, &v->cmc[kEdgeIntersection], why)) return false;
        if (!DecodeCmc(br, bare, &v->cmc[kEdgeObscured], why)) return false;
        v->edge_obscured_ltype = br.ReadBL();
        if (!ReadGuardedBd(br, &v->edge_crease_angle)) {
            *why = "edge_crease_angle 非法";
            return false;
        }
        v->edge_modifier = br.ReadBL();
        if (!DecodeCmc(br, bare, &v->cmc[kEdgeColor], why)) return false;
        if (!ReadGuardedBd(br, &v->edge_opacity)) {
            *why = "edge_opacity 非法";
            return false;
        }
        v->edge_width = br.ReadBS();
        v->edge_overhang = br.ReadBS();
        v->edge_jitter = br.ReadBL();
        if (!DecodeCmc(br, bare, &v->cmc[kEdgeSilhouette], why)) return false;
        v->edge_silhouette_width = br.ReadBS();
        v->edge_halo_gap = br.ReadRC();
        v->edge_isolines = br.ReadBS();
        v->edge_do_hide_precision = br.ReadB();
        v->edge_style_apply = br.ReadBS();
        v->edge_intersection_ltype = br.ReadBS();
        v->display_settings = br.ReadBL();
        v->display_brightness_bl = br.ReadBL();
        v->display_brightness_bd = static_cast<double>(v->display_brightness_bl);
        v->brightness_is_bd = false;
        v->display_shadow_type = br.ReadBL();
        return true;
    } catch (const io::BitStreamError& ex) {
        *why = std::string("字段区解不动（") + ex.what() + "）";
        return false;
    }
}

bool DecodeR2010Field28(io::BitReader& br, VsValues* v, std::string* why) {
    try {
        v->style_type = br.ReadBL();
        if (v->style_type < 0 || v->style_type > 27) {
            *why = "style_type 越界=" + std::to_string(v->style_type);
            return false;
        }
        (void)br.ReadBS();
        v->internal_only = br.ReadB();
        const auto skip_int = [&br] { (void)br.ReadBS(); };
        v->face_lighting_model = br.ReadBL();
        skip_int();
        v->face_lighting_quality = br.ReadBL();
        skip_int();
        v->face_color_mode = br.ReadBL();
        skip_int();
        v->face_modifier = br.ReadBS();
        skip_int();
        if (!ReadGuardedBd(br, &v->face_opacity)) {
            *why = "face_opacity 非法";
            return false;
        }
        skip_int();
        if (!ReadGuardedBd(br, &v->face_specular)) {
            *why = "face_specular 非法";
            return false;
        }
        skip_int();
        if (!DecodeCmc(br, false, &v->cmc[kFaceMono], why)) return false;
        skip_int();
        v->edge_model = br.ReadBL();
        skip_int();
        v->edge_style = br.ReadBL();
        skip_int();
        if (!DecodeCmc(br, false, &v->cmc[kEdgeIntersection], why)) return false;
        skip_int();
        if (!DecodeCmc(br, false, &v->cmc[kEdgeObscured], why)) return false;
        skip_int();
        v->edge_obscured_ltype = br.ReadBL();
        skip_int();
        v->edge_intersection_ltype = br.ReadBL();
        skip_int();
        if (!ReadGuardedBd(br, &v->edge_crease_angle)) {
            *why = "edge_crease_angle 非法";
            return false;
        }
        skip_int();
        v->edge_modifier = br.ReadBL();
        skip_int();
        if (!DecodeCmc(br, false, &v->cmc[kEdgeColor], why)) return false;
        skip_int();
        if (!ReadGuardedBd(br, &v->edge_opacity)) {
            *why = "edge_opacity 非法";
            return false;
        }
        skip_int();
        v->edge_width = br.ReadBL();
        skip_int();
        v->edge_overhang = br.ReadBL();
        skip_int();
        v->edge_jitter = br.ReadBL();
        skip_int();
        if (!DecodeCmc(br, false, &v->cmc[kEdgeSilhouette], why)) return false;
        skip_int();
        v->edge_silhouette_width = br.ReadBL();
        skip_int();
        v->edge_halo_gap = br.ReadBL();
        skip_int();
        v->edge_isolines = br.ReadBL();
        skip_int();
        v->edge_do_hide_precision = br.ReadB();
        skip_int();
        v->display_settings = br.ReadBL();
        skip_int();
        if (!ReadGuardedBd(br, &v->display_brightness_bd)) {
            *why = "display_brightness 非法";
            return false;
        }
        v->brightness_is_bd = true;
        v->display_brightness_bl = static_cast<std::int32_t>(v->display_brightness_bd);
        skip_int();
        v->display_shadow_type = br.ReadBL();
        skip_int();
        return true;
    } catch (const io::BitStreamError& ex) {
        *why = std::string("R2010 字段区解不动（") + ex.what() + "）";
        return false;
    }
}

bool DecodeFooterStrings(std::span<const std::uint8_t> data, const StringRegionSpan& region,
                         bool r2013, std::string* desc, std::string* why) {
    std::vector<std::string> strings;
    std::int64_t end = 0;
    if (!ReadTuStrings(data, region.stream_start, region.footer_start, r2013 ? 2u : 1u, &strings,
                       &end, why))
        return false;
    if (end != region.footer_start) {
        *why = "串区未被 TU 恰好解释完（形制不符）";
        return false;
    }
    *desc = strings.front();
    if (desc->empty() || desc->size() > 255) {
        *why = "desc 长度非法=" + std::to_string(desc->size());
        return false;
    }
    return true;
}

bool NarrowedOk(std::int32_t v, std::int32_t lo, std::int32_t hi) {
    return v >= lo && v <= hi;
}

bool CheckCmcEmittable(const VsValues& v, std::string* why) {
    for (int i = 0; i < 5; ++i) {
        if (v.cmc[i].has_names) {
            *why = "CMC 带色名/色簿串（跨档需串形转换，另票）";
            return false;
        }
    }
    return true;
}

void EmitCmc(io::BitWriter& body, const VsCmc& c, bool bare) {
    if (bare) {
        CmcSlot slot;
        slot.index = c.index;
        slot.rgb = c.rgb;
        slot.flag = c.flag;
        body.WriteBS(static_cast<std::int16_t>(BareIndexForCmc(slot)));
        return;
    }
    body.WriteBS(static_cast<std::int16_t>(c.index));
    body.WriteBL(c.rgb);
    body.WriteRC(c.flag);
}

bool EmitPreFields(io::BitWriter& body, const VsValues& v, bool bare_cmc, bool with_bd45,
                   std::string* why) {
    if (!NarrowedOk(v.face_modifier, 0, 255) ||
        !NarrowedOk(v.edge_width, -32768, 32767) ||
        !NarrowedOk(v.edge_overhang, -32768, 32767) ||
        !NarrowedOk(v.edge_silhouette_width, -32768, 32767) ||
        !NarrowedOk(v.edge_halo_gap, 0, 255) ||
        !NarrowedOk(v.edge_isolines, -32768, 32767) ||
        !NarrowedOk(v.edge_intersection_ltype, -32768, 32767)) {
        *why = "字段值超出 pre-R2007 位宽（值级重发不可逆）";
        return false;
    }
    body.WriteBL(static_cast<std::uint32_t>(v.style_type));
    body.WriteBL(static_cast<std::uint32_t>(v.face_lighting_model));
    body.WriteBL(static_cast<std::uint32_t>(v.face_lighting_quality));
    body.WriteBL(static_cast<std::uint32_t>(v.face_color_mode));
    body.WriteBD(v.face_opacity);
    body.WriteBD(v.face_specular);
    EmitCmc(body, v.cmc[kFaceMono], bare_cmc);
    body.WriteBL(static_cast<std::uint32_t>(v.face_modifier));
    body.WriteBL(static_cast<std::uint32_t>(v.edge_model));
    body.WriteBL(static_cast<std::uint32_t>(v.edge_style));
    EmitCmc(body, v.cmc[kEdgeIntersection], bare_cmc);
    EmitCmc(body, v.cmc[kEdgeObscured], bare_cmc);
    body.WriteBL(static_cast<std::uint32_t>(v.edge_obscured_ltype));
    body.WriteBD(v.edge_crease_angle);
    body.WriteBL(static_cast<std::uint32_t>(v.edge_modifier));
    EmitCmc(body, v.cmc[kEdgeColor], bare_cmc);
    body.WriteBD(v.edge_opacity);
    body.WriteBS(static_cast<std::int16_t>(v.edge_width));
    body.WriteBS(static_cast<std::int16_t>(v.edge_overhang));
    body.WriteBL(static_cast<std::uint32_t>(v.edge_jitter));
    EmitCmc(body, v.cmc[kEdgeSilhouette], bare_cmc);
    body.WriteBS(static_cast<std::int16_t>(v.edge_silhouette_width));
    body.WriteRC(static_cast<std::uint8_t>(v.edge_halo_gap));
    body.WriteBS(static_cast<std::int16_t>(v.edge_isolines));
    body.WriteB(v.edge_do_hide_precision);
    body.WriteBS(static_cast<std::int16_t>(v.edge_style_apply));
    body.WriteBS(static_cast<std::int16_t>(v.edge_intersection_ltype));
    body.WriteBL(static_cast<std::uint32_t>(v.display_settings));
    body.WriteBL(static_cast<std::uint32_t>(v.display_brightness_bl));
    body.WriteBL(static_cast<std::uint32_t>(v.display_shadow_type));
    if (with_bd45) {

        body.WriteBD(v.has_bd45 ? v.bd45 : 0.0);
    }
    body.WriteB(v.internal_only);
    return true;
}

bool EmitR2010Fields(io::BitWriter& body, const VsValues& v, std::string* why) {
    if (!NarrowedOk(v.face_modifier, 0, 255) || !NarrowedOk(v.edge_halo_gap, 0, 255)) {
        *why = "字段值超出 R2010 窄字段位宽（值级重发不可逆）";
        return false;
    }
    body.WriteBL(static_cast<std::uint32_t>(v.style_type));
    body.WriteBS(2);
    body.WriteB(v.internal_only);
    const auto int_one = [&body] { body.WriteBS(1); };
    body.WriteBL(static_cast<std::uint32_t>(v.face_lighting_model));
    int_one();
    body.WriteBL(static_cast<std::uint32_t>(v.face_lighting_quality));
    int_one();
    body.WriteBL(static_cast<std::uint32_t>(v.face_color_mode));
    int_one();
    body.WriteBS(static_cast<std::int16_t>(v.face_modifier));
    int_one();
    body.WriteBD(v.face_opacity);
    int_one();
    body.WriteBD(v.face_specular);
    int_one();
    EmitCmc(body, v.cmc[kFaceMono], false);
    int_one();
    body.WriteBL(static_cast<std::uint32_t>(v.edge_model));
    int_one();
    body.WriteBL(static_cast<std::uint32_t>(v.edge_style));
    int_one();
    EmitCmc(body, v.cmc[kEdgeIntersection], false);
    int_one();
    EmitCmc(body, v.cmc[kEdgeObscured], false);
    int_one();
    body.WriteBL(static_cast<std::uint32_t>(v.edge_obscured_ltype));
    int_one();
    body.WriteBL(static_cast<std::uint32_t>(v.edge_intersection_ltype));
    int_one();
    body.WriteBD(v.edge_crease_angle);
    int_one();
    body.WriteBL(static_cast<std::uint32_t>(v.edge_modifier));
    int_one();
    EmitCmc(body, v.cmc[kEdgeColor], false);
    int_one();
    body.WriteBD(v.edge_opacity);
    int_one();
    body.WriteBL(static_cast<std::uint32_t>(v.edge_width));
    int_one();
    body.WriteBL(static_cast<std::uint32_t>(v.edge_overhang));
    int_one();
    body.WriteBL(static_cast<std::uint32_t>(v.edge_jitter));
    int_one();
    EmitCmc(body, v.cmc[kEdgeSilhouette], false);
    int_one();
    body.WriteBL(static_cast<std::uint32_t>(v.edge_silhouette_width));
    int_one();
    body.WriteBL(static_cast<std::uint32_t>(v.edge_halo_gap));
    int_one();
    body.WriteBL(static_cast<std::uint32_t>(v.edge_isolines));
    int_one();
    body.WriteB(v.edge_do_hide_precision);
    int_one();
    body.WriteBL(static_cast<std::uint32_t>(v.display_settings));
    int_one();
    const double brightness =
        v.brightness_is_bd ? v.display_brightness_bd
                           : static_cast<double>(v.display_brightness_bl);
    body.WriteBD(brightness);
    int_one();
    body.WriteBL(static_cast<std::uint32_t>(v.display_shadow_type));
    int_one();
    return true;
}

constexpr std::uint8_t kR2013bBlockDefault[64] = {
    0x20, 0x34, 0x06, 0x80, 0x90, 0x12, 0x02, 0x40, 0x48, 0x09, 0x01, 0x20, 0x29, 0x92, 0x03, 0x20,
    0x2A, 0x03, 0x20, 0x30, 0x00, 0x00, 0x01, 0x84, 0x00, 0x80, 0xA6, 0x48, 0x0A, 0x06, 0x80, 0xC7,
    0xF8, 0x00, 0x06, 0x10, 0x02, 0x02, 0x40, 0x53, 0x24, 0x05, 0x32, 0x40, 0x53, 0x24, 0x04, 0x80,
    0xA6, 0x48, 0x0C, 0x00, 0x00, 0x00, 0x60, 0x00, 0x4D, 0x20, 0x28, 0x09, 0x01, 0x50, 0x15, 0x01,
};
constexpr std::uint8_t kR2013bBlock2dWireframe[64] = {
    0xA0, 0x34, 0x04, 0x80, 0x90, 0x12, 0x02, 0x40, 0x48, 0x09, 0x01, 0x20, 0x29, 0x92, 0x03, 0x20,
    0x2A, 0x03, 0x20, 0x30, 0x00, 0x00, 0x01, 0x84, 0x00, 0x80, 0xA6, 0x48, 0x0A, 0x06, 0x80, 0xC7,
    0xF8, 0x00, 0x06, 0x10, 0x02, 0x02, 0x40, 0x53, 0x24, 0x05, 0x32, 0x40, 0x53, 0x24, 0x04, 0x80,
    0xA6, 0x48, 0x0C, 0x00, 0x00, 0x00, 0x60, 0x00, 0x4D, 0x20, 0x28, 0x09, 0x01, 0x50, 0x15, 0x01,
};

constexpr std::uint8_t kSavedByEedPayload[31] = {
    0x00, 0x18, 0x00, 0x27, 'A',  'c',  'D',  'b',  'S',  'a',  'v',  'e',  'd',
    'B',  'y',  'O',  'b',  'j',  'e',  'c',  't',  'V',  'e',  'r',  's',  'i',
    'o',  'n',  0x46, 0x00, 0x00};

bool EedHasSavedByMarker(std::span<const std::uint8_t> data, std::int64_t start,
                         std::int64_t end) {
    if (end <= start) return false;
    std::string bits;
    bits.reserve(static_cast<std::size_t>(end - start));
    for (std::int64_t i = start; i < end; ++i)
        bits.push_back(((data[static_cast<std::size_t>(i >> 3)] >> (7 - (i & 7))) & 1) ? '1'
                                                                                       : '0');
    const auto contains = [&](bool unicode) {
        std::string needle;
        for (const char* p = "AcDbSavedByObjectVersion"; *p != '\0'; ++p) {
            const auto c = static_cast<unsigned char>(*p);
            for (int k = 7; k >= 0; --k) needle.push_back(((c >> k) & 1) ? '1' : '0');
            if (unicode)
                for (int k = 0; k < 8; ++k) needle.push_back('0');
        }
        return bits.find(needle) != std::string::npos;
    };
    return contains(false) || contains(true);
}

bool WriteVisualStyleHeadSavedByEed(io::BitWriter& w, std::span<const std::uint8_t> data,
                                    const ObjectHead& head, const format::TargetShape& dst,
                                    std::string* why) {
    if (head.eed_end_bit < head.eed_start_bit + 2) {
        if (why != nullptr) *why = "源 EED 位窗过短（无 BS0 终止位）";
        return false;
    }
    io::BitWriter eed;
    std::string eed_why;
    if (!eed_down::TryWrite(eed, data, head.eed_start_bit, head.eed_end_bit, &eed_why)) {
        if (why != nullptr) *why = "源 EED 降码失败（" + eed_why + "）";
        return false;
    }
    const std::int64_t eed_bits = eed.BitPosition();
    if (eed_bits < 2) {
        if (why != nullptr) *why = "源 EED 降码后不足终止位";
        return false;
    }
    const bool has_marker = EedHasSavedByMarker(data, head.eed_start_bit, head.eed_end_bit);
    const std::vector<std::uint8_t> eed_bytes = eed.Take();
    w.WriteHandleRef(head.own.code, head.own.value);
    w.CopyBitsFrom(eed_bytes, 0, eed_bits - 2);
    if (!has_marker) {
        w.WriteBS(31);
        w.WriteHandleRef(5, 0x12);
        for (const std::uint8_t b : kSavedByEedPayload) w.WriteRC(b);
    }
    w.WriteBS(0);
    w.WriteBL(static_cast<std::uint32_t>(head.num_reactors));
    if (dst.r2004_plus) w.WriteB(head.is_xdic_missing);
    if (dst.r2013_plus) w.WriteB(head.has_ds_data);
    return true;
}

}

void WriteVisualStyleR2013bBlock(io::BitWriter& body, const std::string& description) {
    const auto& block =
        description == "2dWireframe" ? kR2013bBlock2dWireframe : kR2013bBlockDefault;
    for (const std::uint8_t byte : block) body.WriteBits(byte, 8);
}

NamedObjectFrame ReencodeVisualStyleViaStringRegion(std::span<const std::uint8_t> data,
                                                    const FrameEnvelope& env, DwgVersion source,
                                                    const format::TargetShape& dst) {
    ObjectHead head;
    std::string why;
    if (!TryParseObjectHead(data, env.body_bit, source, &head, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "公共头解不动（" + why + "）");
    const auto refuse = [&](const std::string& reason) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head, reason);
    };

    if (source == dst.version)
        return IdentityFrame(data, env, env.raw_type_code, env.canonical_type_code,
                             head.own.value);

    const bool src2010 = IsR2010Plus(source);
    const bool src2013 = source == DwgVersion::kAc1027 || source == DwgVersion::kAc1032;

    VsValues v;
    {
        io::BitReader br(data);
        br.SeekBits(head.body_start_bit);
        if (!IsR2007Plus(source)) {
            br.SetStringMode(io::StringMode::kTv);
            try {
                v.desc = br.ReadTV();
            } catch (const io::BitStreamError& ex) {
                return refuse(std::string("内联 desc 解不动（") + ex.what() + "）");
            }
            if (v.desc.empty() || v.desc.size() > 255)
                return refuse("内联 desc 长度非法=" + std::to_string(v.desc.size()));
            if (!DecodePreField30(br, source == DwgVersion::kAc1015, &v, &why))
                return refuse(why);
            v.internal_only = br.ReadB();
            if (br.BitPosition() != env.hs)
                return refuse("数据区停点不闭合（末位未落句柄流起点）");
        } else {
            if (src2010) {
                if (!DecodeR2010Field28(br, &v, &why)) return refuse(why);
            } else {
                br.SetStringMode(io::StringMode::kTv);
                if (!DecodePreField30(br, false, &v, &why)) return refuse(why);
                try {
                    v.bd45 = br.ReadBD();
                } catch (const io::BitStreamError& ex) {
                    return refuse(std::string("bd2007_45 解不动（") + ex.what() + "）");
                }
                v.has_bd45 = true;
                if (!(v.bd45 >= 0.0 && v.bd45 <= 10.0))
                    return refuse("bd2007_45 越界=" + std::to_string(v.bd45));
                v.internal_only = br.ReadB();
            }
            StringRegionSpan span;
            if (!TryReadStringRegionSpan(data, env.hs, &span, &why))
                return refuse("集中串区定位失败（" + why + "）");
            if (!span.has_strings)
                return refuse("VISUALSTYLE 帧无串页脚（has_strings=0；读侧同判不可读）");
            const std::int64_t fields_end = br.BitPosition();
            if (src2010 && !src2013 && span.stream_start != fields_end)
                return refuse("R2010 字段末位未恰落串区起点（形制不符）");
            if (src2010 && src2013 && span.stream_start < fields_end)
                return refuse("串区起点早于字段末位（形制不符）");
            if (!src2010 && span.stream_start != fields_end)
                return refuse("AC1021 字段末位未恰落串区起点（形制不符）");
            if (!DecodeFooterStrings(data, span, src2013, &v.desc, &why)) return refuse(why);
        }
    }
    if (!CheckCmcEmittable(v, &why)) return refuse(why);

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

    const bool saved_by_eed =
        IsR2007Plus(source) && !dst.r2007_plus &&
        (dst.version == DwgVersion::kAc1018 || dst.version == DwgVersion::kAc1015);
    if (saved_by_eed) {
        if (!WriteVisualStyleHeadSavedByEed(body, data, head, dst, &why)) return refuse(why);
    } else {
        WriteObjectHead(body, data, head, source, dst);
    }
    if (!dst.r2007_plus) {

        try {
            body.WriteTV(v.desc, false);
        } catch (const std::length_error&) {
            return refuse("desc 超出 TV 码页域");
        }
        if (!EmitPreFields(body, v, dst.version == DwgVersion::kAc1015,
                           false, &why))
            return refuse(why);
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

    const bool dst2013 = dst.r2013_plus;
    if (dst.version == DwgVersion::kAc1021) {
        if (!EmitPreFields(body, v, false, true, &why))
            return refuse(why);
    } else {
        if (!EmitR2010Fields(body, v, &why)) return refuse(why);
    }
    if (dst2013) WriteVisualStyleR2013bBlock(body, v.desc);
    std::vector<std::string> strings{v.desc};
    if (dst2013) strings.push_back(kVisualStyleStrokes);
    const StringRegionWrite region = EmitStringRegion(body, strings);
    if (region.hs_local < 0) return refuse("串区重发不可表达（位长越界）");
    WriteHandleStreamHead(body, hs_head, head, dst);
    for (const auto& r : rest) body.WriteHandleRef(r.code, r.value);
    CopyTailPadding(body, data, hs_src_end, env, source == dst.version);

    std::string check_why;
    std::vector<std::uint8_t> bytes = AssembleFrameChecked(body, region, dst.version, &check_why);
    if (bytes.empty()) return refuse("装壳自证失败（" + check_why + "）");
    NamedObjectFrame out;
    out.status = NamedObjectStatus::kReencoded;
    out.bytes = std::move(bytes);
    out.raw_type_code = env.raw_type_code;
    out.canonical_type_code = env.canonical_type_code;
    out.own_handle = head.own.value;
    return out;
}

}
}
