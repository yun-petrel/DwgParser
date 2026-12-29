#include "dwg/core/objects/handle_stream_writer.hpp"

#include <utility>

#include "dwg/core/objects/entity_common_section.hpp"
#include "reader/entity_type_codes.hpp"

namespace dwg::core::objects {
namespace {

using entity_type_codes_internal::kTypeAttDef;
using entity_type_codes_internal::kTypeAttrib;
using entity_type_codes_internal::kTypeDimensionFirst;
using entity_type_codes_internal::kTypeDimensionLast;
using entity_type_codes_internal::kTypeHatch;
using entity_type_codes_internal::kTypeInsert;
using entity_type_codes_internal::kTypeLeader;
using entity_type_codes_internal::kTypeMInsert;
using entity_type_codes_internal::kTypeMLine;
using entity_type_codes_internal::kTypeMLeader;
using entity_type_codes_internal::kTypeMText;
using entity_type_codes_internal::kTypeShape;
using entity_type_codes_internal::kTypeTable;
using entity_type_codes_internal::kTypeText;
using entity_type_codes_internal::kTypeTolerance;
using entity_type_codes_internal::kTypeViewport;

bool Fail(std::string* why, const std::string& message) {
    if (why != nullptr) *why = message;
    return false;
}

bool ValidateCommonSlots(const EntityHandleStream& s, const CommonEntityData& c,
                         const format::TargetShape& dst, std::string* why) {
    if (c.ent_mode == 0 && s.owner.IsNone())
        return Fail(why, "entmode=0，但源句柄流未捕获 owner 槽");
    if (s.reactors.size() != c.num_reactors)
        return Fail(why, "reactor 槽数与公共段不一致");
    if (!dst.r2000 && !c.is_xdic_missing && !s.has_xdic_slot)
        return Fail(why, "目标档要求 xdic 槽，但源句柄流未捕获");
    if (c.ltype_flags == 3 && !s.has_ltype_slot)
        return Fail(why, "ltype_flags=3，但源句柄流未捕获 ltype 槽");
    if (dst.r2007_plus && c.material_flags == 3 && !s.has_material_slot)
        return Fail(why, "material_flags=3，但源句柄流未捕获 material 槽");
    if (dst.r2007_plus && c.shadow_flags == 3 && !s.has_shadow_slot)
        return Fail(why, "shadow_flags=3，但源句柄流未捕获 shadow 槽");
    if (c.plotstyle_flags == 3 && !s.has_plotstyle_slot)
        return Fail(why, "plotstyle_flags=3，但源句柄流未捕获 plotstyle 槽");
    if (dst.r2010_plus && c.has_full_visual_style && !s.has_full_visual_style_slot)
        return Fail(why, "has_full_visual_style，但源句柄流未捕获 full visual style 槽");
    if (dst.r2010_plus && c.has_face_visual_style && !s.has_face_visual_style_slot)
        return Fail(why, "has_face_visual_style，但源句柄流未捕获 face visual style 槽");
    if (dst.r2010_plus && c.has_edge_visual_style && !s.has_edge_visual_style_slot)
        return Fail(why, "has_edge_visual_style，但源句柄流未捕获 edge visual style 槽");
    return true;
}

bool ValidateTypeAxis(const EntityHandleStream& s, DwgVersion src, std::int16_t type,
                      const format::TargetShape& dst, bool type_axis_prepared, std::string* why) {
    if (src == dst.version) return true;
    if (type_axis_prepared) return true;
    const auto count = s.type_axis.size();
    if (type == kTypeInsert || type == kTypeMInsert) {

        if (IsR2000(src) != IsR2000(dst.version)) {
            if (dst.version == DwgVersion::kAc1015 && !IsR2000(src)) {
                return s.type_axis.size() >= 2 ||
                       Fail(why, "INSERT 跨 R2000：源类型轴缺 block/seqend 两槽");
            }
            return Fail(why, "INSERT/MINSERT 跨 R2000 边界的属性链槽序尚未建模");
        }
        return true;
    }
    if (type >= kTypeDimensionFirst && type <= kTypeDimensionLast) {
        return count == 2 || Fail(why, "DIMENSION 类型轴应为 dimstyle+dimblock 两槽");
    }
    if (type == kTypeText || type == kTypeAttrib || type == kTypeAttDef ||
        type == kTypeMText || type == kTypeMLine) {
        return count == 1 || Fail(why, "TEXT/MTEXT/MLINE 类型轴应恰含一枚 style 槽");
    }
    if (type == kTypeTolerance)
        return count == 1 || Fail(why, "TOLERANCE 类型轴应恰含一枚 dimstyle 槽");
    if (type == kTypeLeader)
        return (count >= 2 && count <= 3) || Fail(why, "LEADER 类型轴槽数不在已证范围");
    if (type == kTypeHatch) return true;

    if (type == kTypeShape)
        return count == 1 || Fail(why, "SHAPE 类型轴应恰含一枚 style 槽（实得 " +
                                           std::to_string(count) + "）");
    if (type == kTypeViewport) {
        if (IsR2000(src) != IsR2000(dst.version) ||
            IsR2007Plus(src) != IsR2007Plus(dst.version))
            return Fail(why, "VIEWPORT 跨 R2000/R2007 边界的类型轴槽序尚未建模");
        return true;
    }
    if (type == kTypeMLeader) {
        if (IsR2010Plus(src) != IsR2010Plus(dst.version))
            return Fail(why, "MULTILEADER 跨 R2010 边界的类型轴槽序尚未建模");
        return true;
    }
    if (type == kTypeTable) {

        return true;
    }
    if (count == 0) return true;
    return Fail(why, "未知实体类型带非空 type-axis，跨档拒绝照搬");
}

void WriteRef(io::BitWriter& w, const io::HandleReference& ref) {
    w.WriteHandleRef(ref.code, ref.value);
}

void WriteTypeAxis(io::BitWriter& w, const EntityHandleStream& s) {
    for (const auto& ref : s.type_axis) WriteRef(w, ref);
}

}

bool TryParseEntityHandleStream(std::span<const std::uint8_t> data, std::size_t ms_start,
                                const EntityCommonSection& sec, DwgVersion src_version,
                                EntityHandleStream* out, std::string* reject_reason) {
    if (out == nullptr) return Fail(reject_reason, "输出句柄流为空");
    if (reject_reason != nullptr) reject_reason->clear();
    const std::uint64_t body_end = static_cast<std::uint64_t>(ms_start) + sec.ms_consumed +
                                   sec.r2010_umc_len + sec.ms_size;
    if (body_end > data.size() || data.size() - static_cast<std::size_t>(body_end) < 2)
        return Fail(reject_reason, "帧体末端越界");
    const std::int64_t hs = EntityHandleStreamStartBit(data, ms_start, sec, src_version);
    const std::int64_t end = static_cast<std::int64_t>(body_end * 8);
    if (hs < 0 || hs > end) return Fail(reject_reason, "句柄流起点越界");

    EntityHandleStream parsed;
    parsed.start_bit = hs;
    parsed.end_bit = end;
    try {
        io::BitReader br(data);
        br.SeekBits(hs);
        if (sec.common.ent_mode == 0) parsed.owner = br.ReadHandle();

        constexpr std::uint32_t kMaxReactorsParse = 10000u;
        if (sec.common.num_reactors < 0 ||
            static_cast<std::uint32_t>(sec.common.num_reactors) > kMaxReactorsParse) {
            return Fail(reject_reason, "num_reactors 越界（" +
                                           std::to_string(sec.common.num_reactors) +
                                           "，定义域 0..10000）——公共头解析不可信");
        }
        const auto reactors_count = static_cast<std::uint32_t>(sec.common.num_reactors);
        parsed.reactors.reserve(reactors_count);
        for (std::uint32_t i = 0; i < reactors_count; ++i)
            parsed.reactors.push_back(br.ReadHandle());
        parsed.has_xdic_slot = IsR2000(src_version) || !sec.common.is_xdic_missing;
        if (parsed.has_xdic_slot) parsed.xdic = br.ReadHandle();
        if (IsR2000(src_version) && !sec.common.no_links) {
            parsed.prev = br.ReadHandle();
            parsed.next = br.ReadHandle();
            parsed.has_links_slots = true;
        }
        parsed.layer = br.ReadHandle();
        if (sec.common.ltype_flags == 3) {
            parsed.ltype = br.ReadHandle();
            parsed.has_ltype_slot = true;
        }
        if (IsR2007Plus(src_version)) {
            if (sec.common.material_flags == 3) {
                parsed.material = br.ReadHandle();
                parsed.has_material_slot = true;
            }
            if (sec.common.shadow_flags == 3) {
                parsed.shadow = br.ReadHandle();
                parsed.has_shadow_slot = true;
            }
        }
        if (sec.common.plotstyle_flags == 3) {
            parsed.plotstyle = br.ReadHandle();
            parsed.has_plotstyle_slot = true;
        }
        if (IsR2010Plus(src_version)) {
            if (sec.common.has_full_visual_style) {
                parsed.full_visual_style = br.ReadHandle();
                parsed.has_full_visual_style_slot = true;
            }
            if (sec.common.has_face_visual_style) {
                parsed.face_visual_style = br.ReadHandle();
                parsed.has_face_visual_style_slot = true;
            }
            if (sec.common.has_edge_visual_style) {
                parsed.edge_visual_style = br.ReadHandle();
                parsed.has_edge_visual_style_slot = true;
            }
        }
        while (br.BitPosition() + 8 <= end) {
            const std::int64_t pos = br.BitPosition();
            const std::uint8_t rc = br.ReadRC();
            const std::int64_t bits = 8 + static_cast<std::int64_t>(rc & 0x0F) * 8;
            if (pos + bits > end) {
                br.SeekBits(pos);
                break;
            }
            br.SeekBits(pos);
            parsed.type_axis.push_back(br.ReadHandle());
        }
        parsed.pad_bits = end - br.BitPosition();
        if (parsed.pad_bits < 0 || parsed.pad_bits >= 8)
            return Fail(reject_reason, "句柄流尾部不是合法字节填充");
    } catch (const io::BitStreamError& ex) {
        return Fail(reject_reason, std::string("句柄流读取失败：") + ex.what());
    }
    *out = std::move(parsed);
    return true;
}

bool TryWriteEntityHandleStream(io::BitWriter& w, const EntityHandleStream& stream,
                                const CommonEntityData& common, DwgVersion src_version,
                                std::int16_t type_code, const format::TargetShape& dst,
                                std::string* reject_reason, bool type_axis_prepared) {
    if (reject_reason != nullptr) reject_reason->clear();
    if (!ValidateCommonSlots(stream, common, dst, reject_reason)) return false;
    if (!ValidateTypeAxis(stream, src_version, type_code, dst, type_axis_prepared, reject_reason))
        return false;

    if (common.ent_mode == 0) WriteRef(w, stream.owner);
    for (const auto& ref : stream.reactors) WriteRef(w, ref);
    if (dst.r2000) {
        if (stream.has_xdic_slot)
            WriteRef(w, stream.xdic);
        else
            w.WriteHandleRef(3, 0);
    } else if (!common.is_xdic_missing) {
        WriteRef(w, stream.xdic);
    }
    if (dst.r2000 && !common.no_links) {
        if (stream.has_links_slots) {
            WriteRef(w, stream.prev);
            WriteRef(w, stream.next);
        } else {
            w.WriteHandleRef(4, 0);
            w.WriteHandleRef(4, 0);
        }
    }
    WriteRef(w, stream.layer);
    if (common.ltype_flags == 3) WriteRef(w, stream.ltype);
    if (dst.r2007_plus && common.material_flags == 3) WriteRef(w, stream.material);
    if (dst.r2007_plus && common.shadow_flags == 3) WriteRef(w, stream.shadow);
    if (common.plotstyle_flags == 3) WriteRef(w, stream.plotstyle);
    if (dst.r2010_plus && common.has_full_visual_style) WriteRef(w, stream.full_visual_style);
    if (dst.r2010_plus && common.has_face_visual_style) WriteRef(w, stream.face_visual_style);
    if (dst.r2010_plus && common.has_edge_visual_style) WriteRef(w, stream.edge_visual_style);

    if (dst.version == DwgVersion::kAc1015 && !IsR2000(src_version) &&
        (type_code == kTypeInsert || type_code == kTypeMInsert) && stream.type_axis.size() >= 2) {
        WriteRef(w, stream.type_axis.front());
        if (stream.type_axis.size() > 2) {
            WriteRef(w, stream.type_axis[1]);
            WriteRef(w, stream.type_axis[stream.type_axis.size() - 2]);
        }
        WriteRef(w, stream.type_axis.back());
        return true;
    }
    WriteTypeAxis(w, stream);
    return true;
}

}
