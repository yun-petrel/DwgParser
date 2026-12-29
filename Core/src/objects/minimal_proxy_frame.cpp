#include "dwg/core/objects/minimal_proxy_frame.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/format/target_shape.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/entity_common_section.hpp"
#include "dwg/core/objects/handle_stream_writer.hpp"
#include "dwg/core/objects/object_head_writer.hpp"

#include "dwg/core/objects/frame_tail_pad.hpp"

namespace dwg::core::objects {
namespace {

bool Fail(std::string* why, const std::string& message) {
    if (why != nullptr) *why = message;
    return false;
}

bool TryReadMs(std::span<const std::uint8_t> data, std::size_t pos, std::size_t& consumed,
               std::uint32_t& value) {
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

struct Envelope {
    std::size_t ms_consumed = 0;
    std::uint32_t ms_size = 0;
    std::int16_t type_code = 0;
    std::int64_t body_bit = 0;
    std::int64_t frame_end = 0;
    std::int64_t hs = 0;
};

bool ReadEnvelope(std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion source,
                  Envelope* out, std::string* why) {
    if (out == nullptr) return Fail(why, "信封输出为空");
    Envelope env;
    if (!TryReadMs(data, ms_start, env.ms_consumed, env.ms_size) || env.ms_size == 0)
        return Fail(why, "MS 帧长不可读");
    const std::size_t type_byte = ms_start + env.ms_consumed;
    if (type_byte >= data.size()) return Fail(why, "类型码越出对象流");
    try {
        io::BitReader br(data, type_byte);
        std::size_t umc_len = 0;
        std::uint64_t umc_bits = 0;
        std::int64_t bitsize = 0;
        if (IsR2010Plus(source)) {
            umc_bits = br.ReadUMC();
            umc_len = br.BytePosition() - type_byte;
            env.type_code = br.ReadBOT();
            env.body_bit = br.BitPosition();
        } else {
            env.type_code = br.ReadBS();
            bitsize = br.ReadRL();
            env.body_bit = br.BitPosition();
        }
        env.frame_end = static_cast<std::int64_t>(ms_start) +
                        static_cast<std::int64_t>(env.ms_consumed) +
                        static_cast<std::int64_t>(umc_len) +
                        static_cast<std::int64_t>(env.ms_size) + 2;
        if (env.frame_end > static_cast<std::int64_t>(data.size()) || env.frame_end <= 2)
            return Fail(why, "帧界越出对象流");
        if (IsR2010Plus(source)) {
            env.hs = static_cast<std::int64_t>(type_byte + umc_len) * 8 +
                     static_cast<std::int64_t>(env.ms_size) * 8 -
                     static_cast<std::int64_t>(umc_bits);
        } else {
            env.hs = static_cast<std::int64_t>(type_byte) * 8 + bitsize;
        }
        if (env.hs <= env.body_bit || env.hs > (env.frame_end - 2) * 8)
            return Fail(why, "句柄流起点越界");
    } catch (const io::BitStreamError& ex) {
        return Fail(why, std::string("帧信封读取失败：") + ex.what());
    }
    *out = env;
    return true;
}

std::optional<std::vector<std::uint8_t>> AssembleFrame(io::BitWriter& body,
                                                       std::int64_t hs_local,
                                                       DwgVersion target,
                                                       std::string* why) {

    AlignByTargetPad(body, target);
    auto body_bytes = body.Take();
    if (body_bytes.empty()) return std::nullopt;
    if (body_bytes.size() > 0x7FFF) {
        Fail(why, "帧体超过 MS 15 位上限");
        return std::nullopt;
    }
    io::BitWriter out;
    out.WriteMS(static_cast<std::uint32_t>(body_bytes.size()));
    const std::int64_t body_bits = static_cast<std::int64_t>(body_bytes.size()) * 8;
    out.WriteUMC(static_cast<std::uint64_t>(std::max<std::int64_t>(0, body_bits - hs_local)));
    out.WriteRawBytes(body_bytes);
    out.AlignByte();
    auto full = out.Take();
    io::BitWriter fin(std::move(full));
    fin.WriteCrc16DwgFrom(0);
    return fin.Take();
}

std::optional<std::vector<std::uint8_t>> AssembleFrameForTarget(
    io::BitWriter& body, std::int64_t hs_local_body, std::int16_t type_code, DwgVersion target,
    std::string* why) {

    AlignByTargetPad(body, target);
    auto body_bytes = body.Take();
    if (body_bytes.empty()) return std::nullopt;
    const std::int64_t body_bits = static_cast<std::int64_t>(body_bytes.size()) * 8;
    io::BitWriter out;
    if (!IsR2010Plus(target)) {
        out.WriteMS(static_cast<std::uint32_t>((16 + 32 + body_bits + 7) / 8));
        out.WriteBS(type_code);
        out.WriteRL(static_cast<std::uint32_t>(16 + 32 + body_bits));
        out.WriteRawBytes(body_bytes);
        out.AlignByte();
    } else {
        out.WriteMS(static_cast<std::uint32_t>(body_bytes.size()));
        out.WriteUMC(
            static_cast<std::uint64_t>(std::max<std::int64_t>(0, body_bits - hs_local_body)));
        out.WriteRawBytes(body_bytes);
        out.AlignByte();
    }
    auto full = out.Take();
    io::BitWriter fin(std::move(full));
    fin.WriteCrc16DwgFrom(0);
    return fin.Take();
}

void WriteBytesAsBits(io::BitWriter& w, std::span<const std::uint8_t> bytes,
                      std::int64_t bit_count) {
    if (bit_count <= 0) bit_count = static_cast<std::int64_t>(bytes.size()) * 8;
    std::int64_t left = bit_count;
    for (const auto b : bytes) {
        if (left <= 0) break;
        const int n = static_cast<int>(std::min<std::int64_t>(8, left));
        w.WriteBits(static_cast<std::uint64_t>(b) >> (8 - n), n);
        left -= n;
    }
}

std::optional<std::vector<std::uint8_t>> BuildEntityProxy(
    std::span<const std::uint8_t> source_frame, DwgVersion source, DwgVersion target,
    std::int16_t proxy_type, std::int16_t class_id, std::uint32_t proxy_version,
    std::span<const std::uint8_t> proxy_graphics, std::span<const std::uint8_t> proxy_data,
    std::int64_t proxy_data_bits, std::string* why) {
    EntityCommonSection sec;
    std::string detail;
    if (!TryParseEntityCommonSection(source_frame, 0, source, &sec, &detail))
        return Fail(why, "源实体公共段解不动（" + detail + "）"), std::nullopt;
    EntityHandleStream stream;
    if (!TryParseEntityHandleStream(source_frame, 0, sec, source, &stream, &detail))
        return Fail(why, "源实体句柄流解不动（" + detail + "）"), std::nullopt;

    std::vector<std::uint8_t> common_src(source_frame.begin(), source_frame.end());
    EntityCommonSection write_sec = sec;
    if (!proxy_graphics.empty()) {
        const auto preview_bit = static_cast<std::int64_t>(common_src.size()) * 8;
        common_src.insert(common_src.end(), proxy_graphics.begin(), proxy_graphics.end());
        write_sec.common.has_preview = true;
        write_sec.common.preview_size = static_cast<std::uint32_t>(proxy_graphics.size());
        write_sec.preview_start_bit = preview_bit;
        write_sec.preview_end_bit =
            preview_bit + static_cast<std::int64_t>(proxy_graphics.size()) * 8;
    } else {
        write_sec.common.has_preview = false;
    }

    const auto dst = format::TargetShape::ForVersion(target);
    io::BitWriter body;
    if (IsR2010Plus(target)) body.WriteBOT(proxy_type);

    WriteEntityCommonSection(body, common_src, write_sec, source, dst);
    body.WriteBL(class_id);
    body.WriteBL(proxy_version);
    body.WriteB(false);
    if (!proxy_data.empty()) {
        WriteBytesAsBits(body, proxy_data, proxy_data_bits);
    } else {

        const std::int64_t src_hs = EntityHandleStreamStartBit(source_frame, 0, sec, source);
        if (src_hs > sec.common_end_bit) {
            body.CopyBitsFrom(source_frame, sec.common_end_bit, src_hs - sec.common_end_bit);
        }
    }
    const std::int64_t hs_local = body.BitPosition();

    if (!TryWriteEntityHandleStream(body, stream, write_sec.common, source, proxy_type, dst,
                                    &detail, true))
        return Fail(why, "代理实体句柄流重发失败（" + detail + "）"), std::nullopt;
    return AssembleFrameForTarget(body, hs_local, proxy_type, target, why);
}

std::optional<std::vector<std::uint8_t>> BuildObjectProxy(
    std::span<const std::uint8_t> source_frame, DwgVersion source, DwgVersion target,
    std::int16_t proxy_type, std::int16_t class_id, std::uint32_t proxy_version,
    std::span<const std::uint8_t> proxy_data, std::int64_t proxy_data_bits,
    std::string* why) {
    Envelope env;
    if (!ReadEnvelope(source_frame, 0, source, &env, why)) return std::nullopt;
    ObjectHead head;
    std::string detail;
    if (!TryParseObjectHead(source_frame, env.body_bit, source, &head, &detail))
        return Fail(why, "源对象公共头解不动（" + detail + "）"), std::nullopt;

    io::HandleReference owner;
    std::vector<io::HandleReference> reactors;
    io::HandleReference xdic;
    bool has_xdic = false;

    constexpr std::int32_t kMaxReactors = 100'000;
    if (head.num_reactors < 0 || head.num_reactors > kMaxReactors) {
        return Fail(why, "源对象公共头 num_reactors 越界（" +
                             std::to_string(head.num_reactors) + "，定义域 0..100000）"),
               std::nullopt;
    }
    try {
        io::BitReader hb(source_frame);
        hb.SeekBits(env.hs);
        owner = hb.ReadHandle();
        reactors.reserve(static_cast<std::size_t>(head.num_reactors));
        for (std::int32_t i = 0; i < head.num_reactors; ++i) reactors.push_back(hb.ReadHandle());
        has_xdic = !IsR2004Plus(source) || !head.is_xdic_missing;
        if (has_xdic) xdic = hb.ReadHandle();
    } catch (const io::BitStreamError& ex) {
        return Fail(why, std::string("源对象句柄流头解不动（") + ex.what() + "）"), std::nullopt;
    }

    const auto dst = format::TargetShape::ForVersion(target);
    io::BitWriter body;
    body.WriteBOT(proxy_type);
    body.WriteHandleRef(head.own.code, head.own.value);
    body.CopyBitsFrom(source_frame, head.eed_start_bit, head.eed_end_bit - head.eed_start_bit);
    body.WriteBL(static_cast<std::uint32_t>(head.num_reactors));
    body.WriteB(head.is_xdic_missing);
    if (dst.r2013_plus) body.WriteB(head.has_ds_data);
    body.WriteBL(class_id);
    body.WriteBL(proxy_version);
    body.WriteB(false);
    if (!proxy_data.empty()) {
        WriteBytesAsBits(body, proxy_data, proxy_data_bits);
    } else if (env.hs > head.body_start_bit) {
        body.CopyBitsFrom(source_frame, head.body_start_bit, env.hs - head.body_start_bit);
    }
    const std::int64_t hs_local = body.BitPosition();
    body.WriteHandleRef(owner.code, owner.value);
    for (const auto& r : reactors) body.WriteHandleRef(r.code, r.value);
    const bool dst_has_xdic = !dst.r2004_plus || !head.is_xdic_missing;
    if (dst_has_xdic) {
        if (has_xdic) body.WriteHandleRef(xdic.code, xdic.value);
        else body.WriteHandleRef(3, 0);
    }

    return AssembleFrameForTarget(body, hs_local, proxy_type, target, why);
}

}

std::optional<std::vector<std::uint8_t>> RebuildFrameWithoutPreview(
    std::span<const std::uint8_t> frame, DwgVersion version, std::string* why) {
    if (why != nullptr) why->clear();
    Envelope env;
    if (!ReadEnvelope(frame, 0, version, &env, why)) return std::nullopt;
    EntityCommonSection sec;
    std::string detail;
    if (!TryParseEntityCommonSection(frame, 0, version, &sec, &detail))
        return Fail(why, "帧公共段解不动（" + detail + "）"), std::nullopt;
    if (!sec.common.has_preview) {
        return std::vector<std::uint8_t>(frame.begin(), frame.end());
    }
    const std::int64_t src_hs = EntityHandleStreamStartBit(frame, 0, sec, version);
    if (src_hs < sec.common_end_bit || src_hs > (env.frame_end - 2) * 8)
        return Fail(why, "句柄流起点不自洽"), std::nullopt;
    EntityCommonSection write_sec = sec;
    write_sec.common.has_preview = false;
    const auto dst = format::TargetShape::ForVersion(version);
    io::BitWriter body;
    body.WriteBOT(env.type_code);
    WriteEntityCommonSection(body, frame, write_sec, version, dst);
    const std::int64_t copy_from = sec.common_end_bit;
    const std::int64_t copy_to = (env.frame_end - 2) * 8;
    const std::int64_t hs_local = body.BitPosition() + (src_hs - copy_from);
    body.CopyBitsFrom(frame, copy_from, copy_to - copy_from);

    return AssembleFrame(body, hs_local, version, why);
}

std::optional<std::vector<std::uint8_t>> BuildMinimalProxyFrame(
    std::span<const std::uint8_t> source_frame, DwgVersion source, DwgVersion target,
    std::int16_t proxy_type, std::int16_t class_id, std::uint32_t proxy_version,
    std::span<const std::uint8_t> proxy_graphics, std::span<const std::uint8_t> proxy_data,
    std::int64_t proxy_data_bits, std::string* why) {
    if (why != nullptr) why->clear();
    if (!IsR2010Plus(target) &&
        static_cast<std::uint16_t>(target) < static_cast<std::uint16_t>(DwgVersion::kAc1015)) {
        Fail(why, "代理化目标须 AC1015+");
        return std::nullopt;
    }
    if (class_id < 500) {
        Fail(why, "class_id 不在 per-file 类号域（<500）");
        return std::nullopt;
    }
    if (proxy_type == kProxyEntityTypeCode) {
        return BuildEntityProxy(source_frame, source, target, proxy_type, class_id,
                                proxy_version, proxy_graphics, proxy_data, proxy_data_bits,
                                why);
    }
    if (proxy_type == kProxyObjectTypeCode) {
        if (!proxy_graphics.empty()) {
            Fail(why, "499 代理对象无代理图形槽，graphics 占位不适用");
            return std::nullopt;
        }
        return BuildObjectProxy(source_frame, source, target, proxy_type, class_id,
                                proxy_version, proxy_data, proxy_data_bits, why);
    }
    Fail(why, "未知代理类型码 " + std::to_string(proxy_type));
    return std::nullopt;
}

}
