#include "version_conversion_internal.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <string>

#include "dwg/core/compression/crc.hpp"
#include "dwg/core/format/class_table.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/model/entities/symbol_tables.hpp"
#include "dwg/core/objects/entity_common_section.hpp"
#include "dwg/core/objects/object_walker.hpp"
#include "dwg/core/objects/reader/entity_reader.hpp"

#include "../objects/entity_frame_reencoder_ops.hpp"

namespace dwg::core::version_conversion_detail {
namespace {

constexpr std::array<std::uint8_t, 11> kVxControlBody = {
    0x51, 0x92, 0x00, 0x00, 0x00, 0x00, 0x80, 0x8C, 0xEA, 0x40, 0x30};
constexpr std::int64_t kSelfHandleBit = 42;
constexpr std::int64_t kSelfHandleBits = 24;
constexpr std::int64_t kSelfHandleEnd = kSelfHandleBit + kSelfHandleBits;

constexpr std::int16_t kTypeViewport = 0x22;

std::string HexOf(std::uint64_t v) {
    std::string s;
    for (; v != 0; v >>= 4) s.push_back("0123456789ABCDEF"[v & 0xF]);
    std::reverse(s.begin(), s.end());
    return s.empty() ? std::string("0") : s;
}

}

std::vector<std::uint8_t> BuildR2000VxControlFrame(std::uint64_t control_handle) {
    std::size_t handle_bytes = 0;
    for (std::uint64_t v = control_handle; v != 0; v >>= 8) ++handle_bytes;
    io::BitWriter body;
    body.CopyBitsFrom(kVxControlBody, 0, 10);

    const std::int64_t hs = static_cast<std::int64_t>(56 + 8 * handle_bytes);
    body.WriteRL(static_cast<std::uint32_t>(hs));
    body.WriteHandleRef(0, control_handle);
    body.CopyBitsFrom(kVxControlBody, 66, 6);
    body.CopyBitsFrom(kVxControlBody, 72, 16);
    const auto body_bytes = body.Take();
    io::BitWriter frame;
    frame.WriteMS(static_cast<std::uint32_t>(body_bytes.size()));
    frame.WriteRawBytes(body_bytes);
    frame.WriteCrc16DwgFrom(0);
    return frame.Take();
}

void SynthesizeR2000VxHeaderVars(const Canonical& doc, const R2000VxPlan* vx_plan,
                                 format::HvBag& bag, ConvertStats& stats) {
    constexpr std::int16_t kVxControlType = 0x46;
    std::uint64_t vx_value = 0;
    std::uint64_t last_synth = 0;
    bool synthesized = false;
    std::size_t record_count = 0;
    if (vx_plan != nullptr && vx_plan->active()) {

        vx_value = vx_plan->control_handle;
        last_synth = vx_plan->LastHandle();
        record_count = vx_plan->record_handles.size();
        synthesized = true;
    } else {
        std::uint64_t max_handle = 0;
        std::uint64_t vx_control = 0;
        for (const auto& [handle, offset] : doc.handle_pairs) {
            max_handle = std::max(max_handle, handle);
            if (vx_control != 0 || offset >= doc.objects.size()) continue;
            const auto type = ReadFrameTypeCode(
                std::span<const std::uint8_t>(doc.objects).subspan(offset), doc.source);
            if (type == kVxControlType) vx_control = handle;
        }
        vx_value = vx_control;
        if (vx_control == 0) {
            vx_value = max_handle + 1;
            last_synth = vx_value;
            synthesized = true;
        }
    }
    if (synthesized) {

        const auto it = bag.find("HANDSEED");
        if (it != bag.end()) {
            if (auto* hs = std::get_if<format::HvHandle>(&it->second);
                hs != nullptr && hs->value <= last_synth) {
                *hs = format::HvHandle{hs->code, last_synth + 1};
            }
        }
    }
    bag["VX_TABLE_RECORD"] = format::HvHandle{5, 0};
    bag["VX_CONTROL_OBJECT"] = format::HvHandle{3, vx_value};

    for (const char* name : {"unknown_54", "unknown_55", "unknown_56", "unknown_57"}) {
        bag.erase(name);
    }

    stats.notes.push_back(
        "Header：补写 AC1015 VX 头变量（表记录=(5,0)，控制对象=(3," + std::to_string(vx_value) +
        ")" +
        (synthesized ? "，新句柄=max(handle)+1，HANDSEED 已抬高；VX 表记录 " +
                           std::to_string(record_count) + " 枚"
                     : "，指向源现役 VX_CONTROL，HANDSEED 不动"));
}

R2000VxPlan BuildR2000VxPlan(const Canonical& doc, Diagnostics& diags) {
    R2000VxPlan plan;
    if (doc.objects.empty() || doc.handle_pairs.empty()) return plan;

    if (std::getenv("DWG_R2K_VX_OFF") != nullptr) {
        diags.Info("AC1015 VX：消融闸 DWG_R2K_VX_OFF=1 生效，跳过合成");
        return plan;
    }

    std::uint64_t max_handle = 0;
    std::vector<std::uint64_t> paper;
    std::vector<std::uint64_t> all;
    for (const auto& [handle, offset] : doc.handle_pairs) {
        max_handle = std::max(max_handle, handle);
        if (offset >= doc.objects.size()) continue;
        const auto head = std::span<const std::uint8_t>(doc.objects).subspan(offset);
        if (ReadFrameTypeCode(head, doc.source) != kTypeViewport) continue;
        objects::EntityCommonSection sec;
        std::string why;
        if (!objects::TryParseEntityCommonSection(doc.objects, offset, doc.source, &sec, &why)) {
            diags.Info("AC1015 VX：视口帧公共段解不动（h=0x" + HexOf(handle) + "）：" + why);
            continue;
        }
        all.push_back(handle);

        if (sec.common.ent_mode != 1) continue;
        paper.push_back(handle);
    }
    std::sort(paper.begin(), paper.end());
    std::sort(all.begin(), all.end());
    plan.all_viewports = all;

    {
        const auto walked = objects::WalkObjects(doc.objects, doc.handle_pairs, doc.source, diags);
        auto reader = objects::EntityReader::ForVersion(doc.source);
        for (const auto& frame : walked.frames) {
            if (frame.TypeCode() != 0x33) continue;
            const auto decoded = reader->Decode(doc.objects, frame, diags);
            const auto* layer = dynamic_cast<const LayerRecordObject*>(decoded.entity.get());
            if (layer != nullptr && layer->Name() == "0") {
                plan.layer_zero_handle = frame.Handle();
                break;
            }
        }
    }

    plan.control_handle = max_handle + 1;
    plan.paper_viewports = paper;
    plan.record_handles.reserve(paper.size());
    for (std::size_t i = 0; i < paper.size(); ++i) {
        const std::uint64_t record = plan.control_handle + 1 + i;
        plan.record_handles.push_back(record);
        plan.viewport_to_record.emplace(paper[i], record);
    }
    diags.Info("AC1015 VX：控制表 h=0x" + HexOf(plan.control_handle) + "，纸空间视口 " +
               std::to_string(paper.size()) + " 枚配 VX 表记录（末句柄 h=0x" +
               HexOf(plan.LastHandle()) + "）");
    return plan;
}

std::vector<std::uint8_t> BuildR2000VxRecordFrame(std::uint64_t own, std::uint64_t control,
                                                  std::uint64_t viewport, std::uint64_t prev) {
    io::BitWriter body;
    body.WriteBS(0x47);
    const std::int64_t rl_at = body.BitPosition();
    body.WriteRL(0);
    body.WriteHandleRef(0, own);
    body.WriteBL(0);
    body.WriteBL(0);
    body.WriteBS(0);
    body.WriteB(true);
    body.WriteBS(0);
    body.WriteB(false);
    body.WriteB(true);
    const std::int64_t data_end = body.BitPosition();

    body.WriteHandleRef(4, control);
    body.WriteHandleRef(3, 0);
    body.WriteHandleRef(5, 0);
    body.WriteHandleRef(4, viewport);
    body.WriteHandleRef(5, prev);
    body.AlignByte();
    auto bytes = body.Take();
    objects::PatchRlBits(bytes, static_cast<std::size_t>(rl_at),
                         static_cast<std::uint32_t>(data_end));

    io::BitWriter frame;
    frame.WriteMS(static_cast<std::uint32_t>(bytes.size()));
    frame.WriteRawBytes(bytes);
    frame.WriteCrc16DwgFrom(0);
    return frame.Take();
}

void AppendR2000VxObjects(std::vector<std::uint8_t>* out,
                          std::vector<std::pair<std::uint64_t, std::uint32_t>>* pairs,
                          const R2000VxPlan& plan, ConvertStats& stats) {

    const auto control_frame = BuildR2000VxControlFrame(plan.control_handle);
    if (control_frame.empty()) return;
    const auto control_off = static_cast<std::uint32_t>(out->size());
    out->insert(out->end(), control_frame.begin(), control_frame.end());
    pairs->emplace_back(plan.control_handle, control_off);
    int records = 0;
    for (std::size_t i = 0; i < plan.record_handles.size(); ++i) {
        const std::uint64_t prev = i + 1 < plan.record_handles.size()
                                       ? plan.record_handles[i + 1]
                                       : 0;
        auto frame = BuildR2000VxRecordFrame(plan.record_handles[i], plan.control_handle,
                                             plan.paper_viewports[i], prev);
        const auto off = static_cast<std::uint32_t>(out->size());
        out->insert(out->end(), frame.begin(), frame.end());
        pairs->emplace_back(plan.record_handles[i], off);
        ++records;
    }
    stats.notes.push_back("AC1015 VX：追加控制表 h=0x" + HexOf(plan.control_handle) +
                          " + VX 表记录 " + std::to_string(records) +
                          " 枚（纸空间视口头槽实引用）");
}

}
