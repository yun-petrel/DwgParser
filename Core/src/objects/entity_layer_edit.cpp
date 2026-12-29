#include "dwg/core/objects/entity_layer_edit.hpp"

#include <string>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/entity_common_section.hpp"
#include "entity_frame_patch_internal.hpp"
#include "reader/entity_reader_families.hpp"

namespace dwg::core::objects {

bool TryReadMs(std::span<const std::uint8_t> data, std::size_t offset,
               std::size_t& consumed, std::uint32_t& value) {
    if (offset + 2 > data.size()) return false;
    const std::uint16_t lo = static_cast<std::uint16_t>(data[offset]) |
                              (static_cast<std::uint16_t>(data[offset + 1]) << 8);
    if ((lo & 0x8000) == 0) {
        consumed = 2;
        value = lo;
        return value != 0;
    }
    if (offset + 4 > data.size()) return false;
    const std::uint16_t hi = static_cast<std::uint16_t>(data[offset + 2]) |
                             (static_cast<std::uint16_t>(data[offset + 3]) << 8);
    consumed = 4;
    value = (static_cast<std::uint32_t>(lo & 0x7FFF)) |
            (static_cast<std::uint32_t>(hi) << 15);
    return value != 0;
}

bool PatchFrameLengthFields(std::vector<std::uint8_t>& bytes, std::size_t ms_consumed,
                            std::size_t umc_len, DwgVersion version,
                            std::uint32_t old_bitsize, std::size_t type_code_bits,
                            std::int64_t bitsize_delta, std::int64_t umc_delta,
                            std::uint64_t old_umc, std::string* why) {
    if (IsR2010Plus(version) && umc_delta != 0) {
        const std::int64_t new_umc = static_cast<std::int64_t>(old_umc) + umc_delta;
        if (new_umc <= 0) {
            if (why != nullptr) *why = "UMC 联动越界（句柄流位数 ≤ 0）";
            return false;
        }
        io::BitWriter uw;
        uw.WriteUMC(static_cast<std::uint64_t>(new_umc));
        const auto encoded = uw.Take();
        if (encoded.size() != umc_len) {
            if (why != nullptr)
                *why = "UMC 联动变宽（旧=" + std::to_string(old_umc) + " 新=" +
                       std::to_string(new_umc) + "；编码字节数变化会移位全帧，本刀不接）";
            return false;
        }
        std::copy(encoded.begin(), encoded.end(), bytes.begin() + ms_consumed);
    }
    const std::uint64_t new_ms_value =
        bytes.size() - ms_consumed - (IsR2010Plus(version) ? umc_len : 0) - 2;
    const bool ms_same_width = (ms_consumed == 2 && new_ms_value < 0x8000ull) ||
                               (ms_consumed == 4 && new_ms_value < 0x40000000ull);
    const std::int64_t new_bitsize = static_cast<std::int64_t>(old_bitsize) + bitsize_delta;
    if (!ms_same_width || (!IsR2010Plus(version) && (new_bitsize <= 0 ||
                                                     new_bitsize > 0xFFFFFFFFll))) {
        if (why != nullptr)
            *why = "变宽后帧头长度字段越出本刀射程（MS 宽=" + std::to_string(ms_consumed) +
                   " 新MS=" + std::to_string(new_ms_value) + "）";
        return false;
    }
    if (ms_consumed == 2) {
        bytes[0] = static_cast<std::uint8_t>(new_ms_value & 0xFF);
        bytes[1] = static_cast<std::uint8_t>((new_ms_value >> 8) & 0xFF);
    } else {
        const std::uint16_t lo =
            static_cast<std::uint16_t>((new_ms_value & 0x7FFF) | 0x8000);
        const std::uint16_t hi = static_cast<std::uint16_t>(new_ms_value >> 15);
        bytes[0] = static_cast<std::uint8_t>(lo & 0xFF);
        bytes[1] = static_cast<std::uint8_t>(lo >> 8);
        bytes[2] = static_cast<std::uint8_t>(hi & 0xFF);
        bytes[3] = static_cast<std::uint8_t>(hi >> 8);
    }
    if (!IsR2010Plus(version)) {

        const std::size_t bitsize_bit = (ms_consumed + umc_len) * 8 + type_code_bits;
        io::BitWriter w;
        w.CopyBitsFrom(bytes, 0, static_cast<std::int64_t>(bitsize_bit));
        w.WriteRL(static_cast<std::uint32_t>(new_bitsize));
        const auto tail = w.Take();
        std::copy(tail.begin(), tail.end(), bytes.begin());
    }
    return true;
}

std::optional<std::vector<std::uint8_t>> PatchEntityLayerFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    std::uint64_t new_layer_handle, std::string* reject_reason) {
    const auto fail = [reject_reason](std::string message) {
        if (reject_reason != nullptr) *reject_reason = std::move(message);
        return std::nullopt;
    };

    std::size_t ms_consumed = 0;
    std::uint32_t ms_size = 0;
    if (!TryReadMs(data, ms_start, ms_consumed, ms_size) || ms_size == 0)
        return fail("帧 MS 字段不可读");
    std::size_t umc_len = 0;
    std::uint64_t old_umc = 0;
    if (IsR2010Plus(version)) {
        io::BitReader ub(data, ms_start + ms_consumed);
        old_umc = ub.ReadUMC();
        umc_len = ub.BytePosition() - (ms_start + ms_consumed);
    }
    const std::uint64_t frame_end =
        static_cast<std::uint64_t>(ms_start) + ms_consumed + umc_len + ms_size + 2;
    if (frame_end > data.size()) return fail("帧界越出对象流");

    EntityCommonSection sec;
    std::string why;
    if (!TryParseEntityCommonSection(data, ms_start, version, &sec, &why))
        return fail("公共段解不动（" + why + "）");
    const std::int64_t hs = EntityHandleStreamStartBit(data, ms_start, sec, version);
    if (hs <= 0) return fail("句柄流起点不可定位");

    io::BitReader hb(data);
    hb.SeekBits(hs);
    try {
        if (sec.common.ent_mode == 0) (void)hb.ReadHandle();
        const std::uint32_t reactors =
            sec.common.num_reactors < 10000u ? sec.common.num_reactors : 10000u;
        for (std::uint32_t i = 0; i < reactors; ++i) (void)hb.ReadHandle();
        if (!IsR2004Plus(version) || !sec.common.is_xdic_missing) (void)hb.ReadHandle();
        if (!IsR2004Plus(version) && !sec.common.no_links) {
            (void)hb.ReadHandle();
            (void)hb.ReadHandle();
        }
        const std::int64_t layer_start_bit = hb.BitPosition();
        const io::HandleReference old_ref = hb.ReadHandle();
        const std::int64_t layer_end_bit = hb.BitPosition();
        if (layer_end_bit > static_cast<std::int64_t>(frame_end - 2) * 8)
            return fail("layer 槽越过 CRC 边界（帧残缺）");

        const std::int64_t crc_bit = static_cast<std::int64_t>(frame_end - 2) * 8;
        io::BitWriter w;
        w.CopyBitsFrom(data, static_cast<std::int64_t>(ms_start) * 8,
                       layer_start_bit - static_cast<std::int64_t>(ms_start) * 8);
        w.WriteHandleRef(5, new_layer_handle);
        const std::int64_t new_ref_bits =
            w.BitPosition() - (layer_start_bit - static_cast<std::int64_t>(ms_start) * 8);
        w.CopyBitsFrom(data, layer_end_bit, crc_bit - layer_end_bit);
        const std::int64_t delta_bits = new_ref_bits - (layer_end_bit - layer_start_bit);
        if (delta_bits != 0) w.AlignByte();
        w.WriteCrc16DwgFrom(0);
        auto bytes = w.Take();
        if (delta_bits != 0) {

            std::size_t type_code_bits = 0;
            {
                io::BitReader tb(data, ms_start);
                tb.SeekBits(static_cast<std::int64_t>(ms_start + ms_consumed + umc_len) * 8);
                if (IsR2010Plus(version)) {
                    (void)tb.ReadUMC();
                    (void)tb.ReadBOT();
                } else {
                    (void)tb.ReadBS();
                }
                type_code_bits = static_cast<std::size_t>(tb.BitPosition()) -
                                 static_cast<std::int64_t>(ms_start + ms_consumed + umc_len) * 8;
            }
            if (!PatchFrameLengthFields(bytes, ms_consumed, umc_len, version, sec.bitsize,
                                        type_code_bits, 0, delta_bits,
                                        old_umc, reject_reason))
                return std::nullopt;
        }
        return bytes;
    } catch (const io::BitStreamError&) {
        return fail("句柄流走查越界（帧残缺）");
    }
}

std::optional<std::vector<std::uint8_t>> PatchLayerRecordLockedFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    bool locked, std::string* reject_reason) {
    const auto fail = [reject_reason](std::string message) {
        if (reject_reason != nullptr) *reject_reason = std::move(message);
        return std::nullopt;
    };
    std::size_t ms_consumed = 0;
    std::uint32_t ms_size = 0;
    if (!TryReadMs(data, ms_start, ms_consumed, ms_size) || ms_size == 0)
        return fail("帧 MS 字段不可读");

    std::size_t umc_len = 0;
    std::uint64_t umc_value = 0;
    if (IsR2010Plus(version)) {
        io::BitReader ub(data, ms_start + ms_consumed);
        umc_value = ub.ReadUMC();
        umc_len = ub.BytePosition() - (ms_start + ms_consumed);
    }
    const std::uint64_t frame_end =
        static_cast<std::uint64_t>(ms_start) + ms_consumed + umc_len + ms_size + 2;
    if (frame_end > data.size()) return fail("帧界越出对象流");
    const std::int64_t crc_bit = static_cast<std::int64_t>(frame_end - 2) * 8;

    io::BitReader br(data);
    br.SeekBits(static_cast<std::int64_t>(ms_start + ms_consumed) * 8);
    try {
        std::uint32_t bitsize = 0;
        if (IsR2010Plus(version)) {
            umc_value = br.ReadUMC();
            (void)br.ReadBOT();
            const std::uint64_t obj_start =
                static_cast<std::uint64_t>(ms_start) + ms_consumed + umc_len;
            const std::uint64_t declared_bits =
                (frame_end - 2) > obj_start ? ((frame_end - 2) - obj_start) * 8 : 0;
            const std::uint64_t bits =
                umc_value <= declared_bits ? declared_bits - umc_value : 0;
            bitsize = static_cast<std::uint32_t>(bits < declared_bits ? bits : declared_bits);
        } else {
            (void)br.ReadBS();

            bitsize = static_cast<std::uint32_t>(br.ReadRL());
        }
        (void)br.ReadHandle();
        if (!families::SkipEed(br)) return fail("EED 链解不动");
        const std::int64_t num_reactors = br.ReadBL();
        if (num_reactors < 0 || num_reactors > 100'000) return fail("reactors 计数越界");
        if (version != DwgVersion::kAc1015) (void)br.ReadB();
        if (version == DwgVersion::kAc1027 || version == DwgVersion::kAc1032)
            (void)br.ReadB();

        if (IsR2007Plus(version)) {
            const std::size_t obj_start = IsR2010Plus(version)
                                              ? ms_start + ms_consumed + umc_len
                                              : ms_start + ms_consumed;
            io::BitReader sub(data, 0);
            if (!families::LocateStringArea(data, obj_start, bitsize, &sub))
                return fail("R2007+ 串区定位失败（has_strings=0 / bitsize 异常）；宁拒不猜");
            sub.SetStringMode(io::StringMode::kTu);
            br.AttachStringStream(&sub);
            (void)br.ReadTV();
            br.DetachStringStream();
        } else {
            (void)br.ReadTV();
        }

        if (IsR2007Plus(version)) {
            (void)br.ReadBS();
        } else {
            (void)br.ReadB();
            (void)br.ReadBS();
            (void)br.ReadB();
        }
        const std::int64_t flag0_bit = br.BitPosition();
        const std::uint16_t flag0 = static_cast<std::uint16_t>(br.ReadBS());
        const std::int64_t flag0_end_bit = br.BitPosition();
        if (flag0_end_bit > crc_bit) return fail("flag0 越过 CRC 边界（帧残缺）");
        const std::uint16_t new_flag0 =
            locked ? static_cast<std::uint16_t>(flag0 | 0x8)
                   : static_cast<std::uint16_t>(flag0 & ~0x8u);
        if (new_flag0 == flag0) {

            std::vector<std::uint8_t> bytes(
                data.begin() + static_cast<std::ptrdiff_t>(ms_start),
                data.begin() + static_cast<std::ptrdiff_t>(frame_end));
            return bytes;
        }

        io::BitReader probe(data);
        probe.SeekBits(flag0_bit);
        (void)probe.ReadBS();
        const std::int64_t old_len = probe.BitPosition() - flag0_bit;
        io::BitWriter probe_w;
        probe_w.WriteBS(static_cast<std::int16_t>(new_flag0));
        const std::int64_t new_len = probe_w.BitPosition();
        const std::int64_t delta_bits = new_len - old_len;
        io::BitWriter w;
        w.CopyBitsFrom(data, static_cast<std::int64_t>(ms_start) * 8,
                       flag0_bit - static_cast<std::int64_t>(ms_start) * 8);
        w.WriteBS(new_flag0);
        w.CopyBitsFrom(data, flag0_end_bit, crc_bit - flag0_end_bit);
        if (delta_bits != 0) w.AlignByte();
        w.WriteCrc16DwgFrom(0);
        auto bytes = w.Take();
        if (delta_bits == 0) {
            if (bytes.size() != frame_end - ms_start)
                return fail("重拼帧长不等（同宽翻位应等长）");
            return bytes;
        }

        std::size_t type_code_bits = 0;
        {
            io::BitReader tb(data);
            tb.SeekBits(static_cast<std::int64_t>(ms_start + ms_consumed) * 8);
            if (IsR2010Plus(version)) {
                (void)tb.ReadUMC();
                (void)tb.ReadBOT();
            } else {
                (void)tb.ReadBS();
            }
            type_code_bits = static_cast<std::size_t>(tb.BitPosition()) -
                             static_cast<std::int64_t>(ms_start + ms_consumed) * 8;
        }
        if (!PatchFrameLengthFields(bytes, ms_consumed, umc_len, version, bitsize,
                                    type_code_bits, delta_bits, 0, umc_value,
                                    reject_reason))
            return std::nullopt;
        return bytes;
    } catch (const io::BitStreamError&) {
        return fail("记录走查越界（帧残缺）");
    }
}

}
