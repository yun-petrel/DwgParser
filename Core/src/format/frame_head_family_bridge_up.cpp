#include "dwg/core/format/frame_head_family_bridge_up.hpp"

#include <cctype>
#include <string>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"

namespace dwg::core::format {
namespace detail {

bool IsUpBridgeableFrameClassImpl(const ClassTable& classes, std::int16_t type_code) {

    static constexpr const char* kUpBridgeable[] = {
        "WIPEOUTVARIABLES",
        "ACDBASSOCPERSSUBENTMANAGER",
        "ACDBPERSSUBENTMANAGER",
        "ACSH_BOX_CLASS",
        "ACSH_HISTORY_CLASS",
        "ACAD_EVALUATION_GRAPH",
    };
    for (const auto& r : classes.Records()) {
        if (r.number != type_code) continue;
        std::string name = r.dxf_name;
        for (auto& c : name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        for (const char* cand : kUpBridgeable) {
            if (name == cand) return true;
        }
        return false;
    }
    return false;
}

std::optional<std::vector<std::uint8_t>> BridgeFrameHeadFamilyUpImpl(
    std::span<const std::uint8_t> frame, std::string* why, DwgVersion target) {
    if (why != nullptr) why->clear();
    if (frame.size() < 8) {
        if (why != nullptr) *why = "源帧过短";
        return std::nullopt;
    }
    try {
        io::BitReader src(frame);
        const std::uint32_t ms = src.ReadMS();
        const std::int64_t ms_end_bit = src.BitPosition();
        const std::int64_t type_start = src.BitPosition();
        const std::int16_t type_code = src.ReadBS();
        const std::int64_t type_bits = src.BitPosition() - type_start;
        (void)src.ReadRL();
        const std::int64_t body_start = src.BitPosition();
        const std::int64_t total_bits = static_cast<std::int64_t>(frame.size()) * 8 - 16;
        const std::int64_t body_bits = total_bits - body_start;
        if (ms == 0 || body_bits <= 0) {
            if (why != nullptr) *why = "源帧体为空或 MS=0";
            return std::nullopt;
        }

        const std::int64_t handle_start = ms_end_bit + static_cast<std::int64_t>(ms);

        io::BitReader rl_reader(frame);
        (void)rl_reader.ReadMS();
        (void)rl_reader.ReadBS();
        const std::uint32_t rl_value = rl_reader.ReadRL();
        const std::int64_t umc_value = total_bits - (ms_end_bit + static_cast<std::int64_t>(rl_value));
        if (umc_value < 0 || umc_value > body_bits) {
            if (why != nullptr) *why = "UMC 反推越界（RL 与帧长不符）";
            return std::nullopt;
        }
        (void)handle_start;

        io::BitWriter probe;
        probe.WriteBOT(type_code);
        const std::int64_t bot_bits = probe.BitPosition();
        const std::int64_t dst_body_bits = bot_bits + body_bits;
        const std::uint32_t dst_size = static_cast<std::uint32_t>((dst_body_bits + 7) / 8);

        io::BitWriter dst;
        dst.AlignByte();
        const std::size_t ms_pos = dst.BytePosition();
        dst.WriteMS(dst_size);
        dst.WriteUMC(static_cast<std::uint64_t>(umc_value));
        dst.WriteBOT(type_code);
        dst.CopyBitsFrom(frame, body_start, body_bits);
        dst.AlignByte();
        dst.WriteCrc16DwgFrom(ms_pos);
        auto out = dst.Take();

        io::BitReader chk(out);
        (void)chk.ReadMS();
        const std::uint64_t got_umc = chk.ReadUMC();
        const std::int16_t got_type = chk.ReadBOT();
        const std::int64_t got_body_start = chk.BitPosition();
        const std::int64_t got_body_bits =
            static_cast<std::int64_t>(out.size()) * 8 - 16 - got_body_start;
        if (got_type != type_code || got_umc != static_cast<std::uint64_t>(umc_value) ||
            got_body_bits != body_bits) {
            if (why != nullptr) *why = "帧头回读失配（类型/UMC/体长）";
            return std::nullopt;
        }
        for (std::int64_t i = 0; i < body_bits; ++i) {
            const bool a = (frame[static_cast<std::size_t>((body_start + i) / 8)] >>
                            (7 - ((body_start + i) % 8))) & 1;
            const bool b = (out[static_cast<std::size_t>((got_body_start + i) / 8)] >>
                            (7 - ((got_body_start + i) % 8))) & 1;
            if (a != b) {
                if (why != nullptr) *why = "体位串逐位比对不一致";
                return std::nullopt;
            }
        }

        (void)target;
        return out;
    } catch (const io::BitStreamError& e) {
        if (why != nullptr) *why = std::string("帧头解析异常：") + e.what();
        return std::nullopt;
    }
}

}

bool IsUpBridgeableFrameClass(const ClassTable& classes, std::int16_t type_code) {
    return detail::IsUpBridgeableFrameClassImpl(classes, type_code);
}

std::optional<std::vector<std::uint8_t>> BridgeFrameHeadFamilyUp(
    std::span<const std::uint8_t> frame, std::string* why, DwgVersion target) {
    return detail::BridgeFrameHeadFamilyUpImpl(frame, why, target);
}

}
