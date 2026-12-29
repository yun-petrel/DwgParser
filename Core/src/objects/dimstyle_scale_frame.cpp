#include "dwg/core/objects/dimstyle_scale_frame.hpp"

#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "entity_frame_patch_internal.hpp"
#include "reader/entity_reader_families.hpp"

namespace dwg::core::objects {
namespace {

struct BdWindow {
    std::int64_t start = 0;
    std::int64_t end = 0;
    double value = 0.0;
    bool general = false;
};

constexpr std::int64_t kGeneralBdBits = 66;
constexpr std::int32_t kMaxReactors = 100000;

bool WalkBd(io::BitReader& br, std::int64_t limit, BdWindow* out) {
    const std::int64_t start = br.BitPosition();
    const double v = br.ReadBD();
    const std::int64_t end = br.BitPosition();
    if (end > limit) return false;
    out->start = start;
    out->end = end;
    out->value = v;
    out->general = (end - start) == kGeneralBdBits;
    return true;
}

bool ScaledStaysGeneral(double v, double k) {
    const double scaled = v * k;
    return std::isfinite(scaled) && scaled != 0.0 && scaled != 1.0;
}

}

std::optional<std::vector<std::uint8_t>> PatchDimStyleScaledFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    double k, std::string* reject_reason) {
    const auto fail = [reject_reason](std::string message) {
        if (reject_reason != nullptr) *reject_reason = std::move(message);
        return std::nullopt;
    };
    if (!std::isfinite(k) || k == 1.0)
        return fail("缩放因子非有限或恒等（k=1 应在上游免发）");
    if (IsR2010Plus(version))
        return fail("R2010+ 帧法不在本刀射程（DIMSTYLE 按读侧模型按值重发路径）");

    std::size_t ms_consumed = 0;
    std::uint32_t ms_size = 0;
    if (!TryReadMs(data, ms_start, ms_consumed, ms_size) || ms_size == 0)
        return fail("帧 MS 字段不可读");
    const std::size_t body_start = ms_start + ms_consumed;
    const std::uint64_t frame_end =
        static_cast<std::uint64_t>(ms_start) + ms_consumed + ms_size + 2;
    if (frame_end > data.size()) return fail("帧界越出对象流");

    io::BitReader br(data);
    br.SeekBits(static_cast<std::int64_t>(body_start) * 8);
    std::int64_t limit = 0;
    std::uint32_t old_bitsize = 0;
    std::size_t type_code_bits = 0;
    BdWindow nine[9];
    BdWindow run[8];
    try {
        (void)br.ReadBS();
        type_code_bits = static_cast<std::size_t>(br.BitPosition()) -
                         static_cast<std::int64_t>(body_start) * 8;
        old_bitsize = br.ReadRL();
        limit = static_cast<std::int64_t>(body_start) * 8 +
                static_cast<std::int64_t>(old_bitsize);
        if (limit <= 0 || limit > static_cast<std::int64_t>(frame_end - 2) * 8)
            return fail("RL bitsize 越出帧界（帧残缺）");

        (void)br.ReadHandle();
        if (!families::SkipEed(br)) return fail("EED 走查越界");
        const std::int64_t num_reactors = br.ReadBL();
        if (num_reactors < 0 || num_reactors > kMaxReactors)
            return fail("reactors 计数越界");
        if (IsR2004Plus(version)) (void)br.ReadB();
        (void)br.ReadTV();

        if (IsR2007Plus(version)) {
            (void)br.ReadBS();
        } else {
            (void)br.ReadB();
            (void)br.ReadBS();
            (void)br.ReadB();
        }
        (void)br.ReadTV();
        (void)br.ReadTV();

        for (int i = 0; i < 9; ++i)
            if (!WalkBd(br, limit, &nine[i])) return fail("9BD 量群走查失步");

        for (int i = 0; i < 6; ++i) (void)br.ReadB();
        for (int i = 0; i < 3; ++i) (void)br.ReadBS();
        if (br.BitPosition() > limit) return fail("公差 run 越界");

        for (int i = 0; i < 8; ++i)
            if (!WalkBd(br, limit, &run[i])) return fail("文本行 BD 走查失步（TXT..GAP）");
    } catch (const io::BitStreamError&) {
        return fail("帧走查越界（帧残缺）");
    }

    struct Patch {
        BdWindow w;
        double value = 0.0;
    };
    std::vector<Patch> patches;
    const auto push_scaled = [&](const BdWindow& w, bool is_gap,
                                 const char* name) -> std::optional<std::string> {
        if (!w.general) {
            if (is_gap) {

                if (w.value == 0.0) return std::nullopt;
                if (!ScaledStaysGeneral(w.value, k))
                    return std::string("DIMGAP 捷径 ×k 不可表达");
                patches.push_back({w, w.value * k});
                return std::nullopt;
            }
            return std::nullopt;
        }
        if (!ScaledStaysGeneral(w.value, k))
            return std::string(name) + " 一般档 ×k 落捷径档，同长展不开（C# PushBd 同判）";
        patches.push_back({w, w.value * k});
        return std::nullopt;
    };
    if (auto err = push_scaled(nine[1], false, "DIMASZ")) return fail(*err);
    if (auto err = push_scaled(nine[4], false, "DIMEXE")) return fail(*err);
    if (auto err = push_scaled(run[0], false, "DIMTXT")) return fail(*err);
    if (auto err = push_scaled(run[7], true, "DIMGAP")) return fail(*err);
    if (patches.empty()) return fail("无域可缩（四枚度量全在原样保留射程内）");

    const std::int64_t crc_bit = static_cast<std::int64_t>(frame_end - 2) * 8;
    io::BitWriter w;
    std::int64_t window_delta = 0;
    std::int64_t src_from = static_cast<std::int64_t>(ms_start) * 8;
    for (const auto& p : patches) {
        w.CopyBitsFrom(data, src_from, p.w.start - src_from);
        const std::int64_t before = w.BitPosition();
        w.WriteBD(p.value);
        const std::int64_t new_bits = w.BitPosition() - before;
        window_delta += new_bits - (p.w.end - p.w.start);
        src_from = p.w.end;
    }
    w.CopyBitsFrom(data, src_from, crc_bit - src_from);
    if (window_delta != 0) w.AlignByte();
    w.WriteCrc16DwgFrom(0);
    auto bytes = w.Take();

    if (window_delta != 0) {
        if (!PatchFrameLengthFields(bytes, ms_consumed, 0, version, old_bitsize,
                                    type_code_bits, window_delta,
                                    0, 0, reject_reason))
            return std::nullopt;
    }
    return bytes;
}

}
