#include "dwg/core/objects/object_stream_frame_patch.hpp"

#include <algorithm>
#include <cstddef>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/format/class_table.hpp"
#include "dwg/core/objects/handle_map.hpp"
#include "dwg/core/objects/object_head_writer.hpp"
#include "dwg/core/objects/object_rescan.hpp"
#include "dwg/core/objects/object_stream_edit.hpp"

#include "entity_frame_reencoder_ops.hpp"
#include "named_object_reencoder_internal.hpp"

namespace dwg::core::objects {
namespace {

constexpr std::size_t kMaxPatchedFrames = 4096;
constexpr std::size_t kMaxFrameBytes = 1u << 20;
constexpr std::int64_t kMaxTotalShift = 16ll << 20;

struct FrameSlot {
    std::uint32_t start = 0;
    std::uint32_t end = 0;
    std::uint64_t handle = 0;
    std::int16_t raw_type = 0;
    bool mapped = false;
};

}

std::optional<ObjectStreamFramePatchResult> PatchObjectStreamFrames(
    std::span<const std::uint8_t> objects_content, std::span<const std::uint8_t> handles_content,
    DwgVersion version, const std::map<std::uint64_t, std::vector<std::uint8_t>>& patches,
    Diagnostics& diags, const dwg::core::format::ClassTable* classes) {
    if (objects_content.empty() || handles_content.empty() || patches.empty()) {
        diags.Warn("整帧补丁: 输入为空（对象节/句柄节/补丁表）");
        return std::nullopt;
    }

    if (!IsR2004Plus(version) || version == DwgVersion::kAc1021) {
        diags.Warn("整帧补丁: 仅支持 R2004 家族（AC1018/1024/1027/1032），本档是 " +
                   std::string(VersionSignature(version)));
        return std::nullopt;
    }
    if (patches.size() > kMaxPatchedFrames) {
        diags.Warn("整帧补丁: 补丁帧数越界=" + std::to_string(patches.size()));
        return std::nullopt;
    }

    std::vector<std::uint32_t> starts;
    std::map<std::uint32_t, std::uint64_t> mapped;
    const auto map_raw = ParseHandleOffsets(handles_content, diags);
    std::set<std::uint32_t> seen;
    for (const auto& m : map_raw) {
        if (m.offset == 0 || static_cast<std::uint64_t>(m.offset) + 2 >= objects_content.size())
            continue;
        mapped.emplace(m.offset, m.handle);
        starts.push_back(m.offset);
        seen.insert(m.offset);
    }
    if (starts.empty()) {
        diags.Warn("整帧补丁: 对象映射为空（句柄节解不出偏移）");
        return std::nullopt;
    }
    const auto rescan = RescanUnmappedObjects(objects_content, version, seen, diags);
    for (const auto& f : rescan.frames) starts.push_back(f.MsStart());
    std::sort(starts.begin(), starts.end());
    starts.erase(std::unique(starts.begin(), starts.end()), starts.end());

    std::vector<FrameSlot> slots;
    slots.reserve(starts.size());
    for (const std::uint32_t s : starts) {
        named_object_detail::FrameEnvelope env;
        std::string why;
        if (!named_object_detail::TryReadEnvelope(objects_content, s, version, classes, &env,
                                                  &why))
            continue;
        ObjectHead head;
        std::string head_why;
        if (!TryParseObjectHead(objects_content, env.body_bit, version, &head, &head_why))
            continue;
        const bool is_mapped = mapped.count(s) != 0;
        std::uint64_t handle = head.own.value;
        if (handle == 0 && is_mapped) handle = mapped[s];
        if (handle == 0) continue;
        FrameSlot slot;
        slot.start = s;
        slot.end = static_cast<std::uint32_t>(env.frame_end);
        slot.handle = handle;
        slot.raw_type = env.raw_type_code;
        slot.mapped = is_mapped;
        slots.push_back(slot);
    }
    if (slots.empty()) {
        diags.Warn("整帧补丁: 对象流里没有可定界的帧");
        return std::nullopt;
    }

    for (std::size_t i = 1; i < slots.size(); ++i) {
        if (slots[i].start < slots[i - 1].end) {
            diags.Warn("整帧补丁: 帧重叠（0x" + Hex64(slots[i - 1].start) + "..0x" +
                       Hex64(slots[i - 1].end) + " 与 0x" + Hex64(slots[i].start) + "）");
            return std::nullopt;
        }
    }
    std::map<std::uint64_t, std::vector<const FrameSlot*>> by_handle;
    for (const auto& s : slots) by_handle[s.handle].push_back(&s);

    std::map<std::uint32_t, const FrameSlot*> target;
    for (const auto& [handle, bytes] : patches) {
        const auto hit = by_handle.find(handle);
        if (hit == by_handle.end()) {
            diags.Warn("整帧补丁: 句柄 0x" + Hex64(handle) + " 不在对象流帧清单");
            return std::nullopt;
        }
        const FrameSlot* pick = nullptr;
        int mapped_hits = 0;
        for (const FrameSlot* cand : hit->second) {
            if (!cand->mapped) continue;
            ++mapped_hits;
            pick = cand;
        }
        if (mapped_hits > 1) {
            diags.Warn("整帧补丁: 句柄 0x" + Hex64(handle) + " 命中多枚映射帧（" +
                       std::to_string(mapped_hits) + "）⇒ 替换面不唯一");
            return std::nullopt;
        }
        if (pick == nullptr) {
            if (hit->second.size() != 1) {
                diags.Warn("整帧补丁: 句柄 0x" + Hex64(handle) + " 只有多枚补扫同号帧（" +
                           std::to_string(hit->second.size()) + "）⇒ 替换面不唯一");
                return std::nullopt;
            }
            pick = hit->second.front();
        }
        if (bytes.empty() || bytes.size() > kMaxFrameBytes) {
            diags.Warn("整帧补丁: 句柄 0x" + Hex64(handle) + " 的替换字节越界=" +
                       std::to_string(bytes.size()));
            return std::nullopt;
        }
        named_object_detail::FrameEnvelope penv;
        std::string why;
        if (!named_object_detail::TryReadEnvelope(bytes, 0, version, classes, &penv, &why)) {
            diags.Warn("整帧补丁: 句柄 0x" + Hex64(handle) + " 的替换字节不是自洽帧（" + why +
                       "）");
            return std::nullopt;
        }
        if (penv.frame_end != static_cast<std::int64_t>(bytes.size())) {
            diags.Warn("整帧补丁: 句柄 0x" + Hex64(handle) + " 的替换字节帧界不闭合（声明 " +
                       std::to_string(penv.frame_end) + " / 实际 " +
                       std::to_string(bytes.size()) + "）");
            return std::nullopt;
        }
        if (penv.raw_type_code != pick->raw_type) {
            diags.Warn("整帧补丁: 句柄 0x" + Hex64(handle) + " 的类型码被替换（源 " +
                       std::to_string(pick->raw_type) + " / 补丁 " +
                       std::to_string(penv.raw_type_code) + "）");
            return std::nullopt;
        }
        target.emplace(pick->start, pick);
    }

    ObjectStreamFramePatchResult out;
    out.objects_content.reserve(objects_content.size() + patches.size() * 64);
    std::vector<std::pair<std::uint32_t, std::int64_t>> shifts;
    std::size_t cursor = 0;
    for (const auto& slot : slots) {
        if (slot.start > cursor) {
            out.objects_content.insert(
                out.objects_content.end(),
                objects_content.begin() + static_cast<std::ptrdiff_t>(cursor),
                objects_content.begin() + static_cast<std::ptrdiff_t>(slot.start));
        }
        const auto tit = target.find(slot.start);
        if (tit == target.end()) {
            out.objects_content.insert(
                out.objects_content.end(),
                objects_content.begin() + static_cast<std::ptrdiff_t>(slot.start),
                objects_content.begin() + static_cast<std::ptrdiff_t>(slot.end));
            cursor = slot.end;
            continue;
        }
        const auto& bytes = patches.at(slot.handle);
        out.objects_content.insert(out.objects_content.end(), bytes.begin(), bytes.end());
        const std::int64_t old_len = static_cast<std::int64_t>(slot.end) - slot.start;
        const std::int64_t delta = static_cast<std::int64_t>(bytes.size()) - old_len;
        out.byte_delta += delta;
        if (delta != 0) {
            shifts.push_back({slot.start, delta});
            out.resized = true;
        }
        out.patched_handles.push_back(slot.handle);
        cursor = slot.end;
    }
    if (cursor < objects_content.size()) {
        out.objects_content.insert(
            out.objects_content.end(),
            objects_content.begin() + static_cast<std::ptrdiff_t>(cursor),
            objects_content.end());
    }
    if (out.byte_delta > kMaxTotalShift || out.byte_delta < -kMaxTotalShift) {
        diags.Warn("整帧补丁: 总平移越界=" + std::to_string(out.byte_delta));
        return std::nullopt;
    }
    if (out.patched_handles.size() != patches.size()) {

        diags.Warn("整帧补丁: 落地补丁数不符（请求 " + std::to_string(patches.size()) +
                   " / 实际 " + std::to_string(out.patched_handles.size()) + "）");
        return std::nullopt;
    }

    auto map_offset = [&](std::uint64_t old_off) -> std::uint64_t {
        std::int64_t shifted = static_cast<std::int64_t>(old_off);
        for (const auto& sh : shifts) {
            if (sh.first < old_off) shifted += sh.second;
        }
        return static_cast<std::uint64_t>(shifted);
    };
    auto handles_out = detail::RewriteHandlesPages(handles_content, map_offset);
    if (!handles_out) {
        diags.Warn("整帧补丁: HANDLES 页重排失败（页图不合形或页长越界）");
        return std::nullopt;
    }
    out.handles_content = std::move(*handles_out);
    return out;
}

}
