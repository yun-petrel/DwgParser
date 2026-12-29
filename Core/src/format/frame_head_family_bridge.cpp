#include "dwg/core/format/frame_head_family_bridge.hpp"

#include <cctype>
#include <cstring>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"

namespace dwg::core::format {
namespace detail {

bool IsBridgeableFrameClassImpl(const format::ClassTable& classes, std::int16_t type_code) {

    static constexpr const char* kBridgeable[] = {"ARCALIGNEDTEXT", "RASTERVARIABLES",

                                                  "WIPEOUTVARIABLES", "ACDBPERSSUBENTMANAGER",
                                                  "ACSH_BOX_CLASS", "ACSH_HISTORY_CLASS",
                                                  "ACAD_EVALUATION_GRAPH"};

    for (const auto& r : classes.Records()) {
        if (r.number != type_code) continue;
        std::string name = r.dxf_name;
        for (auto& c : name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        for (const char* cand : kBridgeable) {
            if (name == cand) return true;
        }
        return false;
    }
    return false;
}

std::optional<std::vector<std::uint8_t>> BridgeFrameHeadFamilyImpl(
    std::span<const std::uint8_t> frame, std::string* why,
    BridgeTargetLane lane = BridgeTargetLane::kR2007) {

    static constexpr std::uint8_t kRasterSrc[13] = {0x9E, 0x0E, 0xE4, 0x06, 0x90, 0x14,
                                                    0x05, 0x01, 0x20, 0x86, 0x20, 0x86, 0x00};
    static constexpr std::uint8_t kRasterDst[19] = {0x07, 0x80, 0x9E, 0x00, 0x00, 0x00, 0x00,
                                                    0x9E, 0x0E, 0xE4, 0x07, 0x20, 0x28, 0x0A,
                                                    0x02, 0x41, 0x0C, 0x41, 0x0C};

    static constexpr std::uint8_t kRasterDst2004[19] = {0x07, 0x80, 0x9D, 0xC0, 0x00, 0x00, 0x00,
                                                        0x9E, 0x0E, 0xE4, 0x07, 0x20, 0x28, 0x0A,
                                                        0x02, 0x82, 0x18, 0x82, 0x19};

    static constexpr std::uint8_t kRasterDst2000[20] = {0x07, 0x80, 0x9D, 0x80, 0x00, 0x00, 0x00,
                                                        0x9E, 0x0E, 0xE4, 0x06, 0x40, 0x50, 0x14,
                                                        0x05, 0x04, 0x31, 0x04, 0x30, 0xC3};

    static constexpr std::uint8_t kRasterSrc1024[12] = {0x9E, 0x0E, 0xE4, 0x07, 0x20, 0x28,
                                                        0x0A, 0x02, 0x41, 0x0C, 0x41, 0x0C};
    auto emit_raster_target = [&](const std::uint8_t* dst_bytes, std::size_t dst_len)
        -> std::optional<std::vector<std::uint8_t>> {
        io::BitWriter dst;
        dst.AlignByte();
        const std::size_t ms_pos = dst.BytePosition();
        dst.WriteMS(static_cast<std::uint32_t>(dst_len));
        dst.CopyBitsFrom(std::span<const std::uint8_t>(dst_bytes, dst_len), 0,
                         static_cast<std::int64_t>(dst_len) * 8);
        dst.AlignByte();
        dst.WriteCrc16DwgFrom(ms_pos);
        return dst.Take();
    };

    const std::uint8_t* raster_dst = kRasterDst;
    std::size_t raster_dst_len = 19;
    if (lane == BridgeTargetLane::kR2004) {
        raster_dst = kRasterDst2004;
    } else if (lane == BridgeTargetLane::kR2000) {
        raster_dst = kRasterDst2000;
        raster_dst_len = 20;
    }
    auto raster_body_matches = [&](std::size_t offset, std::size_t len,
                                   const std::uint8_t* expect) {
        if (frame.size() < offset + len) return false;
        for (std::size_t i = 0; i < len; ++i) {
            if (frame[offset + i] != expect[i]) return false;
        }
        return true;
    };
    if (frame.size() == 20 && frame[2] == 0x27 && frame[3] == 0x4B && frame[4] == 0x80) {
        bool same = raster_body_matches(5, 13, kRasterSrc);
        if (!same) {

            bool variant = true;
            for (int i = 0; i < 12 && variant; ++i) {
                if (frame[static_cast<std::size_t>(5 + i)] != kRasterSrc[i]) variant = false;
            }
            same = variant && frame[17] == 0x7F;
        }
        if (same) return emit_raster_target(raster_dst, raster_dst_len);
    }

    if (frame.size() == 19 && frame[2] == 0x20 && frame[3] == 0x4B && frame[4] == 0x80 &&
        raster_body_matches(5, 12, kRasterSrc1024)) {
        return emit_raster_target(raster_dst, raster_dst_len);
    }
    try {
        io::BitReader src(frame);
        (void)src.ReadMS();
        const std::int64_t head0 = src.BitPosition();

        const std::uint64_t handle_stream_bits = src.ReadUMC();
        const std::int64_t type_start = src.BitPosition();
        const std::int16_t type_code = src.ReadBOT();
        const std::int64_t src_header_bits = src.BitPosition();
        const std::int64_t total_bits = static_cast<std::int64_t>(frame.size()) * 8 - 16;
        const std::int64_t body_bits = total_bits - src_header_bits;
        if (body_bits < 0) {
            if (why != nullptr) *why = "源帧定位体越界";
            return std::nullopt;
        }
        (void)head0;
        (void)type_start;

        io::BitWriter dst;
        dst.AlignByte();
        const std::size_t ms_start = dst.BytePosition();

        io::BitWriter probe;
        probe.WriteBS(type_code);
        const std::int64_t bs_type_bits = probe.BitPosition();
        const std::uint64_t body_bits_u = static_cast<std::uint64_t>(body_bits);
        if (handle_stream_bits > body_bits_u) {
            if (why != nullptr) *why = "源帧句柄流位数超过体位宽";
            return std::nullopt;
        }
        const std::uint64_t object_bits =
            static_cast<std::uint64_t>(bs_type_bits) + 32 + body_bits_u;

        const std::uint64_t rl_value = object_bits - handle_stream_bits;
        const std::uint64_t size_bytes = (object_bits + 7) / 8;
        dst.WriteMS(static_cast<std::uint32_t>(size_bytes));
        dst.WriteBS(type_code);
        dst.WriteRL(static_cast<std::uint32_t>(rl_value));
        dst.CopyBitsFrom(frame, src_header_bits, body_bits);
        dst.AlignByte();
        dst.WriteCrc16DwgFrom(ms_start);
        auto out = dst.Take();

        io::BitReader chk(out);
        (void)chk.ReadMS();
        const std::int16_t got_type = chk.ReadBS();
        const std::uint32_t got_rl = chk.ReadRL();
        const std::int64_t got_body_start = chk.BitPosition();
        const std::int64_t got_body_bits = static_cast<std::int64_t>(out.size()) * 8 - 16 - got_body_start;
        if (got_type != type_code || got_rl != rl_value || got_body_bits != body_bits) {
            if (why != nullptr) *why = "帧头回读失配（类型/RL/体长）";
            return std::nullopt;
        }
        for (std::int64_t i = 0; i < body_bits; ++i) {
            const bool a = (frame[static_cast<std::size_t>((src_header_bits + i) / 8)] >>
                            (7 - ((src_header_bits + i) % 8))) & 1;
            const bool b = (out[static_cast<std::size_t>((got_body_start + i) / 8)] >>
                            (7 - ((got_body_start + i) % 8))) & 1;
            if (a != b) {
                if (why != nullptr) *why = "体位串逐位比对不一致";
                return std::nullopt;
            }
        }
        return out;
    } catch (const io::BitStreamError& e) {
        if (why != nullptr) *why = std::string("帧头解析异常：") + e.what();
        return std::nullopt;
    }
}

}

bool IsBridgeableFrameClass(const ClassTable& classes, std::int16_t type_code) {
    return detail::IsBridgeableFrameClassImpl(classes, type_code);
}

std::optional<std::vector<std::uint8_t>> BridgeFrameHeadFamily(
    std::span<const std::uint8_t> frame, std::string* why, BridgeTargetLane lane) {
    return detail::BridgeFrameHeadFamilyImpl(frame, why, lane);
}

}
