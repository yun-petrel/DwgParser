#include "entity_frame_reencoder_growth.hpp"

#include <algorithm>
#include <string>

#include "entity_frame_reencoder_ops.hpp"
#include "dwg/core/format/target_shape.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/objects/object_frame_rekey.hpp"

namespace dwg::core::objects {

void WriteVersionDeltaCommonSection(io::BitWriter& bw, std::span<const std::uint8_t> data,
                                    const EntityCommonSection& sec, DwgVersion source,
                                    DwgVersion target, std::int64_t hs,
                                    CommonSectionLoss* loss) {
    const std::uint16_t legacy_codepage = 0;
    const auto dst_shape = format::TargetShape::ForVersion(target, legacy_codepage);
    EntityCommonSection adjusted = sec;

    if (dst_shape.r2004_plus && source == DwgVersion::kAc1015 &&
        !adjusted.common.is_xdic_missing) {
        try {
            io::BitReader hb(data);
            hb.SeekBits(hs);
            if (adjusted.common.ent_mode == 0) (void)hb.ReadHandle();
            for (std::uint32_t i = 0; i < adjusted.common.num_reactors; ++i)
                (void)hb.ReadHandle();
            adjusted.common.is_xdic_missing = hb.ReadHandle().code == 3;
        } catch (const io::BitStreamError&) {

        }
    }
    WriteEntityCommonSection(bw, data, adjusted, source, dst_shape, loss);
}

bool FinishFrameWithHandleStreamGrowth(io::BitWriter& w, std::int64_t frame_base,
                                       std::int64_t crc_bit, std::size_t ms_consumed,
                                       std::size_t umc_len, bool source_r2010,
                                       std::uint64_t own_handle, std::int16_t type_code,
                                       Diagnostics& diags, std::vector<std::uint8_t>* bytes,
                                       bool* resized) {
    if (bytes == nullptr || resized == nullptr) return false;

    const std::int64_t slot_delta_bits = frame_base + w.BitPosition() - crc_bit;
    if (slot_delta_bits == 0 || (slot_delta_bits & 7) != 0) {
        diags.Warn("帧重编码: 句柄流槽位谱增量不可落盘（h=0x" + Hex64(own_handle) +
                   "，t=" + std::to_string(type_code) + "，增量=" +
                   std::to_string(slot_delta_bits) + " 位）");
        return false;
    }
    w.AlignByte();
    w.WriteCrc16DwgFrom(0);
    *bytes = w.Take();
    const std::uint64_t new_ms_value = static_cast<std::uint64_t>(bytes->size()) - ms_consumed -
                                       (source_r2010 ? umc_len : 0) - 2;
    const bool ms_same_width = (ms_consumed == 2 && new_ms_value < 0x8000ull) ||
                               (ms_consumed == 4 && new_ms_value < 0x40000000ull);
    if (!ms_same_width) {
        diags.Warn("帧重编码: 句柄流增量后 MS 宽度越出本刀射程（h=0x" + Hex64(own_handle) +
                   "，新MS=" + std::to_string(new_ms_value) + "）");
        return false;
    }
    if (ms_consumed == 2) {
        (*bytes)[0] = static_cast<std::uint8_t>(new_ms_value & 0xFF);
        (*bytes)[1] = static_cast<std::uint8_t>((new_ms_value >> 8) & 0xFF);
    } else {
        const std::uint16_t lo =
            static_cast<std::uint16_t>((new_ms_value & 0x7FFF) | 0x8000);
        const std::uint16_t hi = static_cast<std::uint16_t>(new_ms_value >> 15);
        (*bytes)[0] = static_cast<std::uint8_t>(lo & 0xFF);
        (*bytes)[1] = static_cast<std::uint8_t>(lo >> 8);
        (*bytes)[2] = static_cast<std::uint8_t>(hi & 0xFF);
        (*bytes)[3] = static_cast<std::uint8_t>(hi >> 8);
    }

    FinalizeFrameCrc(bytes);
    *resized = true;
    return true;
}

std::vector<std::uint8_t> AssembleCrossFamilyFrame(io::BitWriter& body,
                                                  std::size_t ms_consumed, bool dst_r2010,
                                                  std::int64_t local_handle_stream_bit,
                                                  bool pad_one) {
    if (pad_one) {

        while ((body.BitPosition() & 7) != 0) body.WriteB(true);
    } else {
        body.AlignByte();
    }
    const auto body_bytes = body.Take();
    const std::int64_t hs_local = local_handle_stream_bit < 0 ? 0 : local_handle_stream_bit;
    const std::int64_t body_total_bits = static_cast<std::int64_t>(body_bytes.size()) * 8;
    io::BitWriter out;
    out.WriteMS(static_cast<std::uint32_t>(body_bytes.size()));
    if (dst_r2010) {
        out.WriteUMC(static_cast<std::uint64_t>(
            std::max<std::int64_t>(0, body_total_bits - hs_local)));
    }
    out.WriteRawBytes(body_bytes);
    out.AlignByte();
    auto full = out.Take();
    if (!dst_r2010) {

        std::size_t type_bits = 0;
        {
            io::BitReader tr(full, ms_consumed);
            tr.SeekBits(static_cast<std::int64_t>(ms_consumed) * 8);
            (void)tr.ReadBS();
            type_bits = static_cast<std::size_t>(tr.BitPosition()) - ms_consumed * 8;
        }
        PatchRlBits(full, ms_consumed * 8 + type_bits, static_cast<std::uint32_t>(hs_local));
    }
    io::BitWriter fin(std::move(full));
    fin.WriteCrc16DwgFrom(0);
    return fin.Take();
}

bool FinishVariableLengthSameFamilyFrame(io::BitWriter& w, std::size_t ms_consumed,
                                        std::size_t umc_len, bool source_r2010,
                                        std::int64_t delta_bits, std::int64_t source_bitsize,
                                        std::size_t type_code_bits, std::int16_t type_code,
                                        Diagnostics& diags, std::vector<std::uint8_t>* bytes,
                                        bool* resized, std::int64_t local_handle_stream_bit,
                                        bool pad_one) {
    if (bytes == nullptr || resized == nullptr) return false;
    const bool rewrite_umc = source_r2010 && local_handle_stream_bit >= 0;

    if (pad_one) {
        while ((w.BitPosition() & 7) != 0) w.WriteB(true);
    } else {
        w.AlignByte();
    }
    const std::uint64_t new_umc =
        rewrite_umc ? static_cast<std::uint64_t>(std::max<std::int64_t>(
                          0, w.BitPosition() - local_handle_stream_bit))
                    : 0;
    w.WriteCrc16DwgFrom(0);
    *bytes = w.Take();

    const std::uint64_t new_ms_value = static_cast<std::uint64_t>(bytes->size()) - ms_consumed -
                                       (source_r2010 ? umc_len : 0) - 2;
    const bool ms_same_width = (ms_consumed == 2 && new_ms_value < 0x8000ull) ||
                               (ms_consumed == 4 && new_ms_value < 0x40000000ull);

    const std::int64_t new_bitsize =
        local_handle_stream_bit >= 0
            ? local_handle_stream_bit - static_cast<std::int64_t>(ms_consumed * 8)
            : source_bitsize + delta_bits;
    if (!ms_same_width || (!source_r2010 && (new_bitsize <= 0 || new_bitsize > 0xFFFFFFFFll))) {
        diags.Warn("帧重编码: 变长后帧头长度字段越出本刀射程（MS 宽=" +
                   std::to_string(ms_consumed) + " 新MS=" + std::to_string(new_ms_value) +
                   " 新bitsize=" + std::to_string(new_bitsize) + "，t=" +
                   std::to_string(type_code) + "）");
        return false;
    }
    if (ms_consumed == 2) {
        (*bytes)[0] = static_cast<std::uint8_t>(new_ms_value & 0xFF);
        (*bytes)[1] = static_cast<std::uint8_t>((new_ms_value >> 8) & 0xFF);
    } else {

        const std::uint16_t lo =
            static_cast<std::uint16_t>((new_ms_value & 0x7FFF) | 0x8000);
        const std::uint16_t hi = static_cast<std::uint16_t>(new_ms_value >> 15);
        (*bytes)[0] = static_cast<std::uint8_t>(lo & 0xFF);
        (*bytes)[1] = static_cast<std::uint8_t>(lo >> 8);
        (*bytes)[2] = static_cast<std::uint8_t>(hi & 0xFF);
        (*bytes)[3] = static_cast<std::uint8_t>(hi >> 8);
    }
    if (!source_r2010) {
        PatchRlBits(*bytes, ms_consumed * 8 + type_code_bits,
                    static_cast<std::uint32_t>(new_bitsize));
    } else if (rewrite_umc) {
        if (umc_len == 0 || umc_len > 8 || ms_consumed + umc_len > bytes->size()) {
            diags.Warn("帧重编码: UMC 重写窗口越界（t=" + std::to_string(type_code) + "）");
            return false;
        }
        std::uint64_t remaining = new_umc;
        for (std::size_t i = 0; i < umc_len; ++i) {
            std::uint8_t b = static_cast<std::uint8_t>(remaining & 0x7F);
            remaining >>= 7;
            if (i + 1 < umc_len) b |= 0x80;
            (*bytes)[ms_consumed + i] = b;
        }
        if (remaining != 0) {
            diags.Warn("帧重编码: UMC 新值超出源字段宽度（t=" +
                       std::to_string(type_code) + "，new=" + std::to_string(new_umc) + "）");
            return false;
        }
    }

    FinalizeFrameCrc(bytes);
    *resized = true;
    return true;
}

}
