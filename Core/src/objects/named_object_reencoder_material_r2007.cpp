#include "named_object_reencoder_internal.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/material_string_slots.hpp"
#include "dwg/core/objects/object_frame.hpp"

#include "edit_ops_strings.hpp"
#include "string_region_writer.hpp"

namespace dwg::core::objects {
namespace named_object_detail {

namespace {

namespace SlotOrder = dwg::core::objects::material_slots;
using SourceTable = SlotOrder::SourceTable;

constexpr double kMaterialTranslucence = 0.0;
constexpr double kMaterialSelfIllumination = 0.0;
constexpr double kMaterialReflectivity = 0.0;
constexpr std::uint32_t kMaterialIlluminationModel = 0;
constexpr std::uint32_t kMaterialChannelFlags = 127;
constexpr std::uint32_t kMaterialMode = 0;

struct BitSpan {
    std::int64_t start = 0;
    std::int64_t end = 0;
};

struct MaterialCrossWalk {
    std::string name;
    std::string description;
    SourceTable sources{};
    std::array<std::string, SlotOrder::kMapCount> filenames{};
    std::int64_t chain_start = 0;
    std::int64_t chain_end = 0;
    std::int64_t scalar_end = 0;

    std::array<std::int64_t, SlotOrder::kMapCount> source_end{};

    std::vector<BitSpan> inline_tv_spans;

    double translucence = 0.0;
    double self_illumination = 0.0;
    double reflectivity = 0.0;
    std::uint32_t illumination_model = 0;
    std::uint32_t channel_flags = 127;
    std::uint32_t mode = 0;
};

void WalkMaterialChain(io::BitReader& br, bool central, MaterialCrossWalk* w) {
    auto color = [&br] {
        const std::uint8_t flag = br.ReadRC();
        (void)br.ReadBD();
        if (flag == 1) (void)br.ReadBL();
    };
    auto map = [&br, central, w](std::size_t slot) {
        (void)br.ReadBD();
        (void)br.ReadRC();
        (void)br.ReadRC();
        (void)br.ReadRC();
        for (int i = 0; i < 16; ++i) (void)br.ReadBD();
        const std::uint8_t src = br.ReadRC();
        w->sources[slot] = src;
        w->source_end[slot] = br.BitPosition();
        if (src == 1 && !central) {
            const std::int64_t tv_start = br.BitPosition();
            w->filenames[slot] = br.ReadTV();
            w->inline_tv_spans.push_back({tv_start, br.BitPosition()});
        }
    };
    color();
    color();
    map(0);
    color();
    map(1);
    (void)br.ReadBD();
    map(2);
    (void)br.ReadBD();
    map(3);
    map(4);
    (void)br.ReadBD();
    map(5);
}

bool ReadMaterialCrossWalk(std::span<const std::uint8_t> data, const FrameEnvelope& env,
                           DwgVersion source, std::int64_t body_start_bit, MaterialCrossWalk* w,
                           std::string* why) {
    const auto fail = [why](std::string reason) {
        if (why != nullptr) *why = std::move(reason);
        return false;
    };
    const bool central = IsR2007Plus(source);
    try {
        io::BitReader br(data);
        br.SeekBits(body_start_bit);
        if (!central) {
            w->name = br.ReadTV();
            w->description = br.ReadTV();
            w->chain_start = br.BitPosition();
        } else {
            w->chain_start = body_start_bit;
        }
        WalkMaterialChain(br, central, w);
        w->chain_end = br.BitPosition();
        if (!central) {
            w->scalar_end = w->chain_end;
            if (w->scalar_end != env.hs)
                return fail("数据区停点不闭合（末位未落句柄流起点）");
            return true;
        }

        w->translucence = br.ReadBD();
        w->self_illumination = br.ReadBD();
        w->reflectivity = br.ReadBD();
        w->illumination_model = static_cast<std::uint32_t>(br.ReadBL());
        w->channel_flags = static_cast<std::uint32_t>(br.ReadBL());
        w->mode = static_cast<std::uint32_t>(br.ReadBL());
        w->scalar_end = br.BitPosition();

        StringRegionSpan span;
        std::string span_why;
        if (!TryReadStringRegionSpan(data, env.hs, &span, &span_why))
            return fail("集中串区定位失败（" + span_why + "）");
        if (!span.has_strings) return fail("R2007+ MATERIAL 无串页脚（has_strings=0）");
        if (w->scalar_end != span.stream_start)
            return fail("标量停点未恰落串区起点（Δ=" +
                        std::to_string(w->scalar_end - span.stream_start) + " 位）");

        const std::size_t expected = SlotOrder::ExpectedStringCount(w->sources);
        std::vector<std::string> strings;
        std::int64_t end = 0;
        if (!ReadTuStrings(data, span.stream_start, span.footer_start, expected, &strings, &end,
                           &span_why))
            return fail("串区按槽序（2+" + std::to_string(expected - 2) + " 枚文件名）解不动（" +
                        span_why + "）");
        if (end != span.footer_start)
            return fail("串区枚数超出已定谱槽序（期望 " + std::to_string(expected) +
                        " 枚，串区仍有剩余 TU）");
        w->name = std::move(strings[0]);
        w->description = std::move(strings[1]);
        if (w->name.empty()) return fail("MATERIAL 名字为空（串区 #0 空串）");
        std::size_t at = SlotOrder::kHeaderStrings;
        for (std::size_t i = 0; i < SlotOrder::kMapCount; ++i) {
            if (w->sources[i] != 1) continue;
            w->filenames[i] = std::move(strings[at++]);
        }
        return true;
    } catch (const io::BitStreamError& ex) {
        return fail(std::string("数据区解不动（") + ex.what() + "）");
    }
}

void WriteMaterialR2007aTail(io::BitWriter& body) {
    body.WriteBD(kMaterialTranslucence);
    body.WriteBD(kMaterialSelfIllumination);
    body.WriteBD(kMaterialReflectivity);
    body.WriteBL(static_cast<std::int32_t>(kMaterialIlluminationModel));
    body.WriteBL(static_cast<std::int32_t>(kMaterialChannelFlags));
    body.WriteBL(static_cast<std::int32_t>(kMaterialMode));
}

void CopyChainWithoutInlineTv(io::BitWriter& body, std::span<const std::uint8_t> data,
                              const MaterialCrossWalk& w) {
    std::int64_t pos = w.chain_start;
    for (const auto& span : w.inline_tv_spans) {
        if (span.start > pos)
            body.CopyBitsFrom(data, pos, span.start - pos);
        pos = span.end;
    }
    if (w.chain_end > pos) body.CopyBitsFrom(data, pos, w.chain_end - pos);
}

void CopyChainWithInlineTv(io::BitWriter& body, std::span<const std::uint8_t> data,
                           const MaterialCrossWalk& w) {
    std::int64_t pos = w.chain_start;
    for (std::size_t i = 0; i < SlotOrder::kMapCount; ++i) {
        const std::int64_t at = w.source_end[i];
        if (at > pos) body.CopyBitsFrom(data, pos, at - pos);
        pos = at;
        if (w.sources[i] == 1) WriteTvInline(body, w.filenames[i]);
    }
    if (w.chain_end > pos) body.CopyBitsFrom(data, pos, w.chain_end - pos);
}

std::string FormatDouble(double v) {

    std::string s = std::to_string(v);
    while (!s.empty() && s.back() == '0') s.pop_back();
    if (!s.empty() && s.back() == '.') s.pop_back();
    return s.empty() ? "0" : s;
}

void RecordTailDesignLoss(const MaterialCrossWalk& w, NamedObjectFrame* out) {
    const auto add = [out](const char* field, const std::string& value) {
        out->design_loss.push_back(NamedObjectFrame::DesignLoss{
            field, value, "目标档 pre-R2007 无承载槽（AutoCAD SAVEAS 同判丢弃）"});
    };
    if (w.translucence != 0.0) add("material.translucence", FormatDouble(w.translucence));
    if (w.self_illumination != 0.0)
        add("material.self_illumination", FormatDouble(w.self_illumination));
    if (w.reflectivity != 0.0) add("material.reflectivity", FormatDouble(w.reflectivity));
    if (w.illumination_model != 0)
        add("material.illumination_model", std::to_string(w.illumination_model));
    if (w.channel_flags != 127)
        add("material.channel_flags", std::to_string(w.channel_flags));
    if (w.mode != 0) add("material.mode", std::to_string(w.mode));
}

}

NamedObjectFrame ReencodeMaterialCrossR2007(std::span<const std::uint8_t> data,
                                            const FrameEnvelope& env, DwgVersion source,
                                            const format::TargetShape& dst,
                                            const ObjectHead& head) {
    const auto refuse = [&](const std::string& reason) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head, reason);
    };
    const bool src_r2007 = IsR2007Plus(source);

    MaterialCrossWalk w;
    std::string why;
    if (!ReadMaterialCrossWalk(data, env, source, head.body_start_bit, &w, &why)) return refuse(why);

    if (dst.r2007_plus) {
        if (!TuCentralFits(w.name) || !TuCentralFits(w.description))
            return refuse("串超出 TU 长度域");
    } else if (!TvInlineFits(w.name) || !TvInlineFits(w.description)) {
        return refuse("串超出 TV 长度域");
    }
    for (std::size_t i = 0; i < SlotOrder::kMapCount; ++i) {
        if (w.sources[i] != 1) continue;
        if (dst.r2007_plus ? !TuCentralFits(w.filenames[i]) : !TvInlineFits(w.filenames[i]))
            return refuse("MATERIAL 贴图文件名超出目标档串长度域（槽 " +
                          std::string(SlotOrder::kMapNames[i]) + "）");
    }

    HandleStreamHead hs_head;
    std::vector<io::HandleReference> trailing;
    std::int64_t hs_src_end = env.hs;
    if (!ReadHandleStreamTail(data, env.hs, source, head, 0, &hs_head, &trailing, &hs_src_end,
                              &why))
        return refuse(why);

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);

    std::vector<std::string> strings;
    strings.push_back(w.name);
    strings.push_back(w.description);
    for (std::size_t i = 0; i < SlotOrder::kMapCount; ++i) {
        if (w.sources[i] == 1) strings.push_back(w.filenames[i]);
    }

    NamedObjectFrame out;
    out.raw_type_code = env.raw_type_code;
    out.canonical_type_code = env.canonical_type_code;
    out.own_handle = head.own.value;

    if (src_r2007 && dst.r2007_plus) {

        body.CopyBitsFrom(data, head.body_start_bit, w.scalar_end - head.body_start_bit);
    } else if (!src_r2007 && dst.r2007_plus) {

        CopyChainWithoutInlineTv(body, data, w);
        WriteMaterialR2007aTail(body);
    } else {

        WriteTvInline(body, w.name);
        WriteTvInline(body, w.description);
        CopyChainWithInlineTv(body, data, w);
        RecordTailDesignLoss(w, &out);
    }

    if (dst.r2007_plus) {
        const StringRegionWrite region = EmitStringRegion(body, strings);
        if (region.hs_local < 0) return refuse("串区重发不可表达（位长越界）");
        WriteHandleStreamHead(body, hs_head, head, dst);
        CopyTailPadding(body, data, hs_src_end, env, source == dst.version);

        std::string check_why;
        std::vector<std::uint8_t> bytes =
            AssembleFrameChecked(body, region, dst.version, &check_why);
        if (bytes.empty()) return refuse("装壳自证失败（" + check_why + "）");
        out.status = NamedObjectStatus::kReencoded;
        out.bytes = std::move(bytes);
        return out;
    }

    const std::int64_t hs_local = body.BitPosition();
    WriteHandleStreamHead(body, hs_head, head, dst);
    CopyTailPadding(body, data, hs_src_end, env, source == dst.version);

    out.status = NamedObjectStatus::kReencoded;
    out.bytes = AssembleFrame(body, hs_local, dst.version);
    return out;
}

}
}
