#include "dwg/core/objects/handle_stream_transcode.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/objects/object_frame_rekey.hpp"
#include "reader/entity_type_codes.hpp"

namespace dwg::core::objects {
namespace {

constexpr std::uint8_t kSlotXdicEmpty = 0x30;
constexpr std::uint8_t kSlotLinkNull = 0x40;

bool SourceHasPrevNext(const EntityCommonSection& sec, DwgVersion src_version) {
    return src_version == DwgVersion::kAc1015 && !sec.common.no_links;
}

enum class InsertChainRewrite { kRewritten, kNotApplicable, kError };

InsertChainRewrite TryRewriteInsertAttribChain(std::span<const std::uint8_t> data,
                                               std::int64_t layer_bit,
                                               std::int64_t tail_end_bit, io::BitWriter& w,
                                               std::string* why) {

    io::BitReader br(data);
    br.SeekBits(layer_bit);
    std::vector<io::HandleReference> rest;
    std::int64_t head_end = 0;
    try {
        (void)br.ReadHandle();
        (void)br.ReadHandle();
        head_end = br.BitPosition();

        while (tail_end_bit - br.BitPosition() >= 8) {
            rest.push_back(br.ReadHandle());
            if (br.BitPosition() > tail_end_bit) return InsertChainRewrite::kNotApplicable;
        }
    } catch (const io::BitStreamError& ex) {
        if (why != nullptr) *why = std::string("INSERT 属性链走查越界：") + ex.what();
        return InsertChainRewrite::kError;
    }

    if (rest.size() < 2) return InsertChainRewrite::kNotApplicable;

    w.CopyBitsFrom(data, layer_bit, head_end - layer_bit);

    w.WriteHandleRef(4, rest.front().value);
    w.WriteHandleRef(4, rest[rest.size() - 2].value);
    w.WriteHandleRef(rest.back().code, rest.back().value);
    return InsertChainRewrite::kRewritten;
}

bool SourceHasXdic(const EntityCommonSection& sec, DwgVersion src_version) {
    if (src_version == DwgVersion::kAc1015) return true;
    return !sec.common.is_xdic_missing;
}

bool RewriteMLeaderTypeAxis(std::span<const std::uint8_t> data, std::int64_t layer_bit,
                            std::int64_t tail_end_bit, const EntityCommonSection& sec,
                            io::BitWriter& w, std::size_t line_count, std::string* why) {
    std::vector<io::HandleReference> refs;
    {
        io::BitReader br(data);
        br.SeekBits(layer_bit);
        while (tail_end_bit - br.BitPosition() >= 8) {
            try {
                refs.push_back(br.ReadHandle());
            } catch (const io::BitStreamError&) {
                break;
            }
        }
    }
    std::size_t base = 1;
    if (sec.common.ltype_flags == 3) ++base;
    if (sec.common.plotstyle_flags == 3) ++base;
    const std::size_t drop = 2 * line_count;
    if (refs.size() < base + drop + 5) {
        if (why != nullptr)
            *why = "MLeader 类型轴引用数不足（base=" + std::to_string(base) +
                   " drop=" + std::to_string(drop) + " refs=" + std::to_string(refs.size()) + "）";
        return false;
    }
    for (std::size_t i = 0; i < base; ++i) w.WriteHandleRef(refs[i].code, refs[i].value);
    for (std::size_t i = base + drop; i < refs.size(); ++i)
        w.WriteHandleRef(refs[i].code, refs[i].value);
    if (why != nullptr) why->clear();
    return true;
}

std::int64_t SkipToLayerSlot(std::span<const std::uint8_t> data, std::int64_t hs_bit,
                             const EntityCommonSection& sec, DwgVersion src_version,
                             std::string* why) {
    io::BitReader br(data);
    br.SeekBits(hs_bit);
    try {
        if (sec.common.ent_mode == 0) (void)br.ReadHandle();
        for (std::uint32_t i = 0; i < sec.common.num_reactors; ++i) {
            (void)br.ReadHandle();
        }
        if (SourceHasXdic(sec, src_version)) (void)br.ReadHandle();
        if (SourceHasPrevNext(sec, src_version)) {
            (void)br.ReadHandle();
            (void)br.ReadHandle();
        }
        return br.BitPosition();
    } catch (const io::BitStreamError& ex) {
        if (why != nullptr) *why = std::string("句柄流前缀走查越界：") + ex.what();
        return -1;
    }
}

}

bool TranscodeEntityHandleStream(std::span<const std::uint8_t> data, std::int64_t hs_bit,
                                 std::int64_t tail_end_bit, const EntityCommonSection& sec,
                                 DwgVersion src_version, DwgVersion dst_version,
                                 std::int16_t type_code, io::BitWriter& w, std::string* why,
                                 std::size_t mleader_line_count) {
    if (hs_bit < 0 || tail_end_bit <= hs_bit) {
        if (why != nullptr) *why = "句柄流区间不自洽";
        return false;
    }
    const bool src_pre2010 = src_version == DwgVersion::kAc1015;
    const bool dst_pre2010 = dst_version == DwgVersion::kAc1015;

    if (src_pre2010 == dst_pre2010) {
        w.CopyBitsFrom(data, hs_bit, tail_end_bit - hs_bit);
        if (why != nullptr) why->clear();
        return true;
    }

    const std::int64_t layer_bit =
        SkipToLayerSlot(data, hs_bit, sec, src_version, why);
    if (layer_bit < 0) return false;
    if (layer_bit > tail_end_bit) {
        if (why != nullptr) *why = "句柄流槽位越出帧尾";
        return false;
    }

    const std::int64_t owner_start = hs_bit;
    std::int64_t prefix_end = layer_bit;
    {

        io::BitReader br(data);
        br.SeekBits(hs_bit);
        try {
            if (sec.common.ent_mode == 0) (void)br.ReadHandle();
            for (std::uint32_t i = 0; i < sec.common.num_reactors; ++i) (void)br.ReadHandle();
        } catch (const io::BitStreamError& ex) {
            if (why != nullptr) *why = std::string("句柄流前缀重读越界：") + ex.what();
            return false;
        }
        prefix_end = br.BitPosition();
    }
    w.CopyBitsFrom(data, owner_start, prefix_end - owner_start);

    if (dst_pre2010) {

        if (SourceHasXdic(sec, src_version)) {
            io::BitReader br(data);
            br.SeekBits(prefix_end);
            const std::int64_t before = br.BitPosition();
            try {
                (void)br.ReadHandle();
                w.CopyBitsFrom(data, before, br.BitPosition() - before);
            } catch (const io::BitStreamError& ex) {
                if (why != nullptr) *why = std::string("xdic 槽搬运越界：") + ex.what();
                return false;
            }
        } else {
            w.WriteRC(kSlotXdicEmpty);
        }

        w.WriteRC(kSlotLinkNull);
        w.WriteRC(kSlotLinkNull);
    } else {

        bool xdic_nonempty = false;
        if (SourceHasXdic(sec, src_version)) {
            io::BitReader br(data);
            br.SeekBits(prefix_end);
            try {

                const auto code = br.ReadHandle().code;
                xdic_nonempty = code != 3;
            } catch (const io::BitStreamError&) {
                xdic_nonempty = false;
            }
        }
        if (xdic_nonempty) {

            io::BitReader br(data);
            br.SeekBits(prefix_end);
            try {
                io::BitWriter tmp;
                (void)br.ReadHandle();
                const auto after = br.BitPosition();
                w.CopyBitsFrom(data, prefix_end, after - prefix_end);
            } catch (const io::BitStreamError& ex) {
                if (why != nullptr) *why = std::string("xdic 槽搬运越界：") + ex.what();
                return false;
            }
        }

    }

    if (dst_pre2010 && IsR2010Plus(src_version) &&
        type_code == entity_type_codes_internal::kTypeMLeader && mleader_line_count > 0) {
        return RewriteMLeaderTypeAxis(data, layer_bit, tail_end_bit, sec, w, mleader_line_count,
                                      why);
    }
    if (dst_pre2010 && !src_pre2010 &&
        (type_code == kTypeInsert || type_code == kTypeMInsert)) {
        const auto rewritten =
            TryRewriteInsertAttribChain(data, layer_bit, tail_end_bit, w, why);
        if (rewritten == InsertChainRewrite::kError) return false;
        if (rewritten == InsertChainRewrite::kRewritten) {
            if (why != nullptr) why->clear();
            return true;
        }

    }
    w.CopyBitsFrom(data, layer_bit, tail_end_bit - layer_bit);
    if (why != nullptr) why->clear();
    return true;
}

std::optional<std::vector<std::uint8_t>> PatchViewportHandleStream(
    std::span<const std::uint8_t> frame, std::uint64_t own, std::uint64_t prev,
    std::uint64_t next, std::string* why) {
    const auto fail = [&](const std::string& reason) -> std::optional<std::vector<std::uint8_t>> {
        if (why != nullptr) *why = reason;
        return std::nullopt;
    };
    if (frame.size() < 6) return fail("VIEWPORT 帧过短");
    std::int64_t hs = 0;
    std::int64_t end = 0;
    std::vector<io::HandleReference> refs;
    try {
        io::BitReader br(frame);
        (void)br.ReadMS();
        const std::size_t type_byte = br.BytePosition();
        (void)br.ReadBS();
        const std::uint32_t rl = br.ReadRL();
        hs = static_cast<std::int64_t>(type_byte) * 8 + rl;
        end = (static_cast<std::int64_t>(frame.size()) - 2) * 8;
        if (hs <= 0 || hs >= end) return fail("VIEWPORT 句柄流起点越界");
        br.SeekBits(hs);
        while (br.BitPosition() + 8 <= end) {
            const auto pos = br.BitPosition();
            io::HandleReference ref;
            try {
                ref = br.ReadHandle();
            } catch (const io::BitStreamError&) {
                br.SeekBits(pos);
                break;
            }
            if (br.BitPosition() > end) {
                br.SeekBits(pos);
                break;
            }
            refs.push_back(ref);
        }
    } catch (const io::BitStreamError& ex) {
        return fail(std::string("VIEWPORT 帧头解不动：") + ex.what());
    }
    std::size_t slot = refs.size();
    for (std::size_t i = 0; i + 1 < refs.size(); ++i) {
        if (refs[i].code == 4 && refs[i].value == 0 && refs[i + 1].code == 4 &&
            refs[i + 1].value == 0) {
            slot = i;
            break;
        }
    }
    if (slot == refs.size()) return fail("VIEWPORT prev/next 双空槽未找到");
    if (prev != 0 && prev > own) return fail("VIEWPORT prev 序号越界");
    if (next != 0 && next < own) return fail("VIEWPORT next 序号越界");
    refs[slot] = prev == 0 ? io::HandleReference{4, 0}
                           : io::HandleReference{12, own - prev};
    refs[slot + 1] = next == 0 ? io::HandleReference{4, 0}
                               : io::HandleReference{10, next - own};
    refs.push_back(io::HandleReference{5, 0});

    if (refs.size() >= 5) {
        const std::size_t n = refs.size();
        if (refs[n - 5].code == 4 && refs[n - 4].code == 5 && refs[n - 3].code == 4 &&
            refs[n - 2].code == 3)
            refs.erase(refs.end() - 5, refs.end() - 1);
    }
    try {
        io::BitWriter w;
        w.CopyBitsFrom(frame, 0, hs);
        for (const auto& ref : refs) w.WriteHandleRef(ref.code, ref.value);
        w.AlignByte();
        std::vector<std::uint8_t> content = w.Take();
        const std::uint32_t ms = static_cast<std::uint32_t>(content.size()) - 2;
        if (ms >= 0x8000) return fail("VIEWPORT 帧长超 MS 域");
        content[0] = static_cast<std::uint8_t>(ms & 0xFF);
        content[1] = static_cast<std::uint8_t>((ms >> 8) & 0x7F);
        content.push_back(0);
        content.push_back(0);
        FinalizeFrameCrc(&content);
        return content;
    } catch (const io::BitStreamError& ex) {
        return fail(std::string("VIEWPORT 句柄流重发越界：") + ex.what());
    }
}

}
