#include "dwg/core/objects/entity_common_section.hpp"

#include <algorithm>
#include <string>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/objects/object_head_eed_down.hpp"
#include "dwg/core/objects/object_head_eed_up.hpp"
#include "dwg/core/objects/object_frame.hpp"
#include "reader/entity_reader_dispatch.hpp"
#include "reader/entity_reader_families.hpp"

namespace dwg::core::objects {
namespace {

bool TryReadMs(std::span<const std::uint8_t> data, std::size_t pos,
               std::size_t& consumed, std::uint32_t& value) {
    std::uint32_t result = 0;
    std::size_t p = pos;
    for (int shift = 0; shift <= 15; shift += 15) {
        if (p + 2 > data.size()) return false;
        const std::uint16_t w =
            static_cast<std::uint16_t>(data[p] | (data[p + 1] << 8));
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

[[nodiscard]] bool AtLeast(DwgVersion v, DwgVersion lo) noexcept {
    return static_cast<std::uint16_t>(v) >= static_cast<std::uint16_t>(lo);
}

}

bool TryParseEntityCommonSection(std::span<const std::uint8_t> data,
                                 std::size_t ms_start, DwgVersion version,
                                 EntityCommonSection* out,
                                 std::string* reject_reason) {
    const auto fail = [&](const char* reason) {
        if (reject_reason != nullptr) *reject_reason = reason;
        return false;
    };
    if (out == nullptr) return fail("输出结构为空");

    std::size_t ms_len = 0;
    std::uint32_t size = 0;
    if (!TryReadMs(data, ms_start, ms_len, size) || size == 0) {
        return fail("MS 帧长不可读");
    }
    out->ms_consumed = static_cast<std::uint32_t>(ms_len);
    out->ms_size = size;
    std::size_t pos = ms_start + ms_len;
    const bool r2010_plus = IsR2010Plus(version);
    if (r2010_plus) {
        std::size_t umc_len = 0;
        std::uint64_t umc = 0;
        if (!TryReadUmc(data, pos, umc_len, umc)) return fail("UMC 不可读");
        pos += umc_len;
        out->r2010_umc_len = static_cast<std::uint32_t>(umc_len);
    }

    out->common = CommonEntityData{};
    try {
        io::BitReader br(data, pos);

        if (r2010_plus) {
            (void)br.ReadBOT();
        } else {
            (void)br.ReadBS();
            out->bitsize = static_cast<std::uint32_t>(br.ReadRL());
        }
        out->section_start_bit = br.BitPosition();

        out->own = br.ReadHandle();

        out->eed_start_bit = br.BitPosition();
        if (!families::SkipEed(br)) return fail("EED 链解不动");
        out->eed_end_bit = br.BitPosition();

        CommonEntityData& c = out->common;
        const bool r2000 = version == DwgVersion::kAc1015;
        c.has_preview = br.ReadB();
        if (c.has_preview) {
            const std::uint64_t psz = r2000 || !r2010_plus
                                          ? static_cast<std::uint64_t>(br.ReadRL())
                                          : br.ReadBLL();
            c.preview_size = static_cast<std::uint32_t>(
                psz > 0xFFFFFFFFull ? 0xFFFFFFFFull : psz);
            out->preview_start_bit = br.BitPosition();
            if (psz > 0 && psz <= br.BytesRemaining()) {
                br.SetPosition(br.BytePosition() + static_cast<std::size_t>(psz),
                               br.BitOffset());
            }
            out->preview_end_bit = br.BitPosition();
        } else {
            out->preview_start_bit = out->preview_end_bit = br.BitPosition();
        }
        c.ent_mode = br.ReadBB();
        c.num_reactors = static_cast<std::uint32_t>(br.ReadBL());
        if (r2000) {
            c.no_links = br.ReadB();
            out->r2000_color_raw = br.ReadBS();
            c.color_index = static_cast<std::uint16_t>(out->r2000_color_raw & 0x1FF);
            out->color_start_bit = out->color_end_bit = br.BitPosition();
        } else {
            out->xdic_missing_bit = br.BitPosition();
            c.is_xdic_missing = br.ReadB();
            if (AtLeast(version, DwgVersion::kAc1027)) {
                out->has_ds_data = br.ReadB();
            }
            out->color_start_bit = br.BitPosition();
            const auto enc = families::ReadEncColorEx(br);
            out->color_end_bit = br.BitPosition();
            c.color_index = static_cast<std::uint16_t>(enc.index & 0x1FF);
            c.true_color = enc.true_color;
            c.has_true_color = enc.has_true_color;
        }
        c.linetype_scale = br.ReadBD();
        c.ltype_flags = br.ReadBB();

        if (!r2000 && AtLeast(version, DwgVersion::kAc1021)) {
            c.material_flags = br.ReadBB();
            c.shadow_flags = br.ReadRC();
        }
        c.plotstyle_flags = br.ReadBB();
        if (!r2000 && r2010_plus) {
            c.has_full_visual_style = br.ReadB();
            c.has_face_visual_style = br.ReadB();
            c.has_edge_visual_style = br.ReadB();
        }
        c.invisible = br.ReadBS();
        c.line_weight = br.ReadRC();
        out->common_end_bit = br.BitPosition();
    } catch (const io::BitStreamError& ex) {
        return fail(ex.what());
    }
    if (reject_reason != nullptr) reject_reason->clear();
    return true;
}

void WriteEntityCommonSection(io::BitWriter& w, std::span<const std::uint8_t> source,
                              const EntityCommonSection& sec, DwgVersion src_version,
                              const format::TargetShape& dst, CommonSectionLoss* loss) {
    const bool src_r2000 = src_version == DwgVersion::kAc1015;
    const bool dst_r2000 = dst.r2000;

    const bool same_color_family = src_r2000 == dst_r2000;

    w.WriteHandleRef(sec.own.code, sec.own.value);

    bool eed_written = false;
    if (sec.eed_end_bit > sec.eed_start_bit && IsR2007Plus(src_version) && !dst.r2007_plus) {
        std::string why;
        if (eed_down::TryWrite(w, source, sec.eed_start_bit, sec.eed_end_bit, &why)) {
            eed_written = true;
        } else {

            eed_down::NoteFallback(why);
        }
    } else if (sec.eed_end_bit > sec.eed_start_bit && !IsR2007Plus(src_version) &&
               dst.r2007_plus) {
        std::string why;
        if (eed_up::TryWrite(w, source, sec.eed_start_bit, sec.eed_end_bit, &why)) {
            eed_written = true;
        } else {

            eed_up::NoteFallback(why);
        }
    }
    if (!eed_written) {
        w.CopyBitsFrom(source, sec.eed_start_bit, sec.eed_end_bit - sec.eed_start_bit);
    }

    const CommonEntityData& c = sec.common;
    w.WriteB(c.has_preview);
    if (c.has_preview) {

        if (!dst.r2010_plus) {
            w.WriteRL(c.preview_size);
        } else {
            w.WriteBLL(c.preview_size);
        }
        w.CopyBitsFrom(source, sec.preview_start_bit,
                       sec.preview_end_bit - sec.preview_start_bit);
    }
    w.WriteBB(c.ent_mode);
    w.WriteBL(c.num_reactors);
    if (dst_r2000) {
        w.WriteB(c.no_links);
        if (same_color_family) {
            w.WriteBS(sec.r2000_color_raw);
        } else {

            w.WriteBS(static_cast<std::int16_t>(c.color_index));
            if (loss != nullptr && (c.has_true_color || c.true_color != 0))
                loss->true_color_dropped = true;
        }
    } else {
        w.WriteB(c.is_xdic_missing);
        if (dst.r2013_plus) w.WriteB(sec.has_ds_data);
        if (same_color_family) {

            w.CopyBitsFrom(source, sec.color_start_bit,
                           sec.color_end_bit - sec.color_start_bit);
        } else {

            w.WriteBS(static_cast<std::int16_t>(c.color_index));
        }
    }
    w.WriteBD(c.linetype_scale);
    w.WriteBB(c.ltype_flags);
    if (!dst_r2000 && dst.r2007_plus) {

        w.WriteBB(c.material_flags);
        w.WriteRC(c.shadow_flags);
    } else if (loss != nullptr && AtLeast(src_version, DwgVersion::kAc1021) &&
               (c.material_flags != 0 || c.shadow_flags != 0)) {

        loss->material_dropped = true;
    }
    w.WriteBB(c.plotstyle_flags);
    if (!dst_r2000 && dst.r2010_plus) {
        w.WriteB(c.has_full_visual_style);
        w.WriteB(c.has_face_visual_style);
        w.WriteB(c.has_edge_visual_style);
    } else if (loss != nullptr && !src_r2000 &&
               (c.has_full_visual_style || c.has_face_visual_style || c.has_edge_visual_style)) {

        loss->visual_style_dropped = true;
    }
    w.WriteBS(c.invisible);
    w.WriteRC(c.line_weight);
}

void WriteEntityCommonSection(io::BitWriter& w, std::span<const std::uint8_t> source,
                              const EntityCommonSection& sec, DwgVersion version) {
    WriteEntityCommonSection(w, source, sec, version, format::TargetShape::ForVersion(version));
}

std::int64_t EntityHandleStreamStartBit(std::span<const std::uint8_t> data,
                                        std::size_t ms_start,
                                        const EntityCommonSection& sec,
                                        DwgVersion version) {

    ObjectFrame frame;
    frame.SetBodyStart(static_cast<std::uint32_t>(ms_start + sec.ms_consumed));
    frame.SetBodyEnd(static_cast<std::uint32_t>(ms_start + sec.ms_consumed +
                                                sec.r2010_umc_len + sec.ms_size));
    return HandleStreamStartBit(data, frame, IsR2010Plus(version), sec.bitsize);
}

}
