#include "dwg/core/format/cross_version_convert.hpp"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/format/container_r2004.hpp"
#include "dwg/core/format/r2004_writer.hpp"
#include "dwg/core/format/section_transform.hpp"
#include "dwg/core/format/target_shape.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/objects/entity_frame_reencoder.hpp"
#include "dwg/core/objects/entity_frame_version_reencoder.hpp"
#include "dwg/core/objects/handle_map.hpp"
#include "dwg/core/objects/object_head_eed_down.hpp"
#include "dwg/core/objects/object_head_eed_up.hpp"

namespace dwg::core::format {
namespace {

DwgVersion SignatureOf(std::span<const std::uint8_t> data) noexcept {
    if (data.size() < 6) return DwgVersion::kUnknown;
    return ParseVersionSignature(
        std::string_view(reinterpret_cast<const char*>(data.data()), 6));
}

bool UsesR2004Container(DwgVersion v) noexcept {
    return IsR2004Plus(v) && v != DwgVersion::kAc1021;
}

struct FrameSpan {
    std::uint64_t handle = 0;
    std::uint32_t offset = 0;
    std::uint32_t end = 0;
};

bool TryReadMs(std::span<const std::uint8_t> data, std::size_t offset, std::size_t& consumed,
               std::uint32_t& value) noexcept {
    if (offset + 2 > data.size()) return false;
    const std::uint16_t lo = static_cast<std::uint16_t>(data[offset]) |
                             (static_cast<std::uint16_t>(data[offset + 1]) << 8);
    if ((lo & 0x8000u) == 0) {
        consumed = 2;
        value = lo;
        return value != 0;
    }
    if (offset + 4 > data.size()) return false;
    const std::uint16_t hi = static_cast<std::uint16_t>(data[offset + 2]) |
                             (static_cast<std::uint16_t>(data[offset + 3]) << 8);
    consumed = 4;
    value = (static_cast<std::uint32_t>(lo & 0x7FFFu)) |
            (static_cast<std::uint32_t>(hi) << 15);
    return value != 0;
}

bool PatchSignature(std::vector<std::uint8_t>* bytes, DwgVersion target) {
    const std::string_view sig = VersionSignature(target);
    if (sig.size() != 6 || bytes->size() < 6) return false;
    std::copy(sig.begin(), sig.end(), bytes->begin());
    return true;
}

bool RejectIsLoss(objects::CrossVersionReject r) noexcept {
    switch (r) {
        case objects::CrossVersionReject::kParseFailed:
        case objects::CrossVersionReject::kBitUnaligned:
        case objects::CrossVersionReject::kFrameTooLarge:
            return true;
        default:
            return false;
    }
}

}

const char* ConvertStatusName(ConvertStatus s) noexcept {
    switch (s) {
        case ConvertStatus::kConverted: return "converted";
        case ConvertStatus::kSameVersion: return "same-version";
        case ConvertStatus::kTargetUnsupported: return "target-unsupported";
        case ConvertStatus::kContainerBridgeMissing: return "container-bridge-missing";
        case ConvertStatus::kFramesUncovered: return "frames-uncovered";
        case ConvertStatus::kAssemblyFailed: return "assembly-failed";
        case ConvertStatus::kEmptyInput: return "empty-input";
        case ConvertStatus::kVersionUnreadable: return "version-unreadable";
    }
    return "unknown";
}

FrameConvertOutcome ConvertObjectFrames(const FrameConvertRequest& request, Diagnostics& diags) {
    FrameConvertOutcome out;
    FrameConvertReport& rep = out.report;
    const format::TargetShape dst = format::TargetShape::ForVersion(request.target);

    auto fail = [&out](ConvertStatus status, std::string why) {
        out.status = status;
        out.blocked_reason = std::move(why);
        out.ok = false;
        return std::move(out);
    };

    objects::eed_up::ResetFallback();
    objects::eed_down::ResetFallback();

    const auto map_raw = objects::ParseHandleOffsets(request.handles, diags);
    if (map_raw.empty()) {
        return fail(ConvertStatus::kAssemblyFailed,
                    "对象映射为空（Handles 节解不出句柄偏移）");
    }
    std::vector<FrameSpan> frames;
    frames.reserve(map_raw.size());
    for (const auto& m : map_raw) {
        if (m.offset == 0 || static_cast<std::uint64_t>(m.offset) + 2 >= request.objects.size())
            continue;
        std::size_t consumed = 0;
        std::uint32_t ms_size = 0;
        if (!TryReadMs(request.objects, m.offset, consumed, ms_size) || ms_size == 0) {
            return fail(ConvertStatus::kAssemblyFailed,
                        "句柄 0x" + std::to_string(m.handle) + " 的帧 MS 不可读");
        }

        std::size_t umc_len = 0;
        if (IsR2010Plus(request.source)) {
            try {
                io::BitReader ub(request.objects, m.offset + consumed);
                (void)ub.ReadUMC();
                umc_len = ub.BytePosition() - (m.offset + consumed);
            } catch (const io::BitStreamError&) {
                return fail(ConvertStatus::kAssemblyFailed,
                            "句柄 0x" + std::to_string(m.handle) + " 的 UMC 探针越界");
            }
        }
        const std::uint64_t end =
            static_cast<std::uint64_t>(m.offset) + consumed + umc_len + ms_size + 2;
        if (end > request.objects.size()) {
            return fail(ConvertStatus::kAssemblyFailed,
                        "句柄 0x" + std::to_string(m.handle) + " 的帧越出对象流");
        }
        frames.push_back({m.handle, m.offset, static_cast<std::uint32_t>(end)});
    }
    if (frames.empty()) {
        return fail(ConvertStatus::kAssemblyFailed, "对象流里没有可定界的帧");
    }
    std::sort(frames.begin(), frames.end(),
              [](const FrameSpan& a, const FrameSpan& b) { return a.offset < b.offset; });

    for (std::size_t i = 1; i < frames.size(); ++i) {
        if (frames[i].offset < frames[i - 1].end) {
            return fail(ConvertStatus::kAssemblyFailed,
                        "对象流帧重叠（0x" + std::to_string(frames[i - 1].offset) + "..0x" +
                        std::to_string(frames[i - 1].end) + " 与 0x" +
                        std::to_string(frames[i].offset) + "）");
        }
    }

    rep.frames_total = static_cast<int>(frames.size());
    std::vector<std::vector<std::uint8_t>> new_frames(frames.size());
    for (std::size_t i = 0; i < frames.size(); ++i) {
        Diagnostics frame_diags;
        auto verdict = objects::ReencodeEntityFrameToVersion(
            request.objects, frames[i].offset, request.source, dst, frame_diags,
            nullptr, nullptr, false);
        if (!verdict) {
            return fail(ConvertStatus::kAssemblyFailed,
                        "句柄 0x" + std::to_string(frames[i].handle) +
                        " 的帧连帧界都判不出（几何区/公共段解不动）");
        }
        if (!verdict->in_scope) {
            ++rep.reject_by_reason[objects::CrossVersionRejectName(verdict->reject)];
            ++rep.uncovered_types[verdict->type_code];

            if (request.policy == FramePolicy::kCarryWithNamedLoss) {

                ++rep.frames_carried;
                ++rep.carried_by_type[verdict->type_code];
            } else if (RejectIsLoss(verdict->reject)) {
                ++rep.frames_rejected;
            } else {
                ++rep.frames_out_of_scope;
            }
            continue;
        }
        auto executed = objects::ReencodeEntityFrameTo(
            request.objects, frames[i].offset, request.source, request.target, frame_diags,
            nullptr, nullptr, 0,
            nullptr);
        if (executed && executed->in_scope && !executed->bytes.empty()) {
            ++rep.frames_reencoded;

            if (executed->bytes != verdict->bytes) {
                ++rep.frames_exec_byte_diff;
                return fail(ConvertStatus::kFramesUncovered,
                            "句柄 0x" + std::to_string(frames[i].handle) +
                                " 的裁决体与执行体重编码字节不一致（两写侧分家）");
            }
            new_frames[i] = std::move(executed->bytes);
            continue;
        }

        return fail(ConvertStatus::kFramesUncovered,
                    "句柄 0x" + std::to_string(frames[i].handle) +
                        " 的执行体重编码失败（拒绝回落裁决体字节）");
    }

    if (objects::eed_up::HasFallback()) {
        return fail(ConvertStatus::kFramesUncovered,
                    "帧核：升级向 EED 重编失败（" + objects::eed_up::LastFallback() + "）");
    }
    if (objects::eed_down::HasFallback()) {
        return fail(ConvertStatus::kFramesUncovered,
                    "帧核：降码向 EED 重编失败（" + objects::eed_down::LastFallback() + "）");
    }

    const int not_reencoded = rep.frames_rejected + rep.frames_out_of_scope;
    if (not_reencoded != 0 && request.policy == FramePolicy::kStrict &&
        !request.allow_partial_coverage_for_selftest) {
        return fail(ConvertStatus::kFramesUncovered,
                    "全量门槛：(" + std::to_string(not_reencoded) + "/" +
                    std::to_string(rep.frames_total) + ") 帧无法按目标档重编码（射程外 " +
                    std::to_string(rep.frames_out_of_scope) + " · 判不出 " +
                    std::to_string(rep.frames_rejected) + "）");
    }

    std::vector<std::uint8_t> rebuilt;
    rebuilt.reserve(request.objects.size());
    std::uint32_t prev = 0;
    for (std::size_t i = 0; i < frames.size(); ++i) {
        if (frames[i].offset > prev) {
            rebuilt.insert(rebuilt.end(),
                           request.objects.begin() + static_cast<std::ptrdiff_t>(prev),
                           request.objects.begin() + static_cast<std::ptrdiff_t>(frames[i].offset));
        }
        if (new_frames[i].empty()) {

            rebuilt.insert(rebuilt.end(),
                           request.objects.begin() + static_cast<std::ptrdiff_t>(frames[i].offset),
                           request.objects.begin() + static_cast<std::ptrdiff_t>(frames[i].end));
        } else {
            rebuilt.insert(rebuilt.end(), new_frames[i].begin(), new_frames[i].end());
        }
        prev = frames[i].end;
    }
    if (prev < request.objects.size()) {
        rebuilt.insert(rebuilt.end(), request.objects.begin() + static_cast<std::ptrdiff_t>(prev),
                       request.objects.end());
    }
    out.bytes = std::move(rebuilt);
    out.ok = true;
    return out;
}

ConvertResult ConvertDwgToVersion(std::span<const std::uint8_t> source, DwgVersion target,
                                  Diagnostics& diags, const ConvertOptions& options) {
    ConvertResult result;
    ConvertReport& rep = result.report;
    rep.target = target;
    rep.source_bytes = source.size();

    if (source.empty()) {
        rep.status = ConvertStatus::kEmptyInput;
        rep.blocked_reason = "输入为空";
        return result;
    }
    rep.source = SignatureOf(source);
    if (rep.source == DwgVersion::kUnknown) {
        rep.status = ConvertStatus::kVersionUnreadable;
        rep.blocked_reason = "首部签名不可辨";
        return result;
    }
    if (rep.source == target) {
        rep.status = ConvertStatus::kSameVersion;
        rep.blocked_reason = "源档 == 目标档（无需转换）";
        return result;
    }

    if (!UsesR2004Container(target) || !UsesR2004Container(rep.source)) {
        rep.status = ConvertStatus::kContainerBridgeMissing;
        rep.blocked_reason =
            std::string("跨容器（源 ") + std::string(VersionSignature(rep.source)) + " → 目标 " +
            std::string(VersionSignature(target)) +
            "）：R2000 与 R2004+ 的节地址体系不同，需 M4 容器桥与 AC1021 的 R2007 容器腿";
        diags.Info("跨档转换: " + rep.blocked_reason);
        return result;
    }

    bool aborted = false;

    ConvertStatus abort_status = ConvertStatus::kAssemblyFailed;
    std::string abort_why;

    format::SectionTransform transform =
        [&](const format::SectionEditInput& in) -> std::optional<std::vector<std::uint8_t>> {
        if (in.name != "AcDb:AcDbObjects") return std::nullopt;
        if (aborted) return std::nullopt;

        FrameConvertRequest req;
        req.objects = in.content;
        req.handles = in.handles_content;
        req.source = rep.source;
        req.target = target;
        req.selection = FrameSelection{};
        req.policy = FramePolicy::kStrict;
        req.allow_partial_coverage_for_selftest = options.allow_partial_coverage_for_selftest;

        auto frames_out = ConvertObjectFrames(req, diags);
        rep.frames_total = frames_out.report.frames_total;
        rep.frames_reencoded = frames_out.report.frames_reencoded;
        rep.frames_carried = frames_out.report.frames_carried;
        rep.frames_rejected = frames_out.report.frames_rejected;
        rep.frames_out_of_scope = frames_out.report.frames_out_of_scope;
        rep.frames_exec_byte_diff = frames_out.report.frames_exec_byte_diff;
        rep.reject_by_reason = std::move(frames_out.report.reject_by_reason);
        rep.uncovered_types = std::move(frames_out.report.uncovered_types);
        if (!frames_out.ok) {
            aborted = true;
            abort_status = frames_out.status;
            abort_why = std::move(frames_out.blocked_reason);
            return std::nullopt;
        }
        return std::move(frames_out.bytes);
    };

    auto assembled = R2004Writer::TryBuild(source, diags, transform);
    if (aborted) {
        rep.status = abort_status;
        rep.blocked_reason = std::move(abort_why);
        diags.Info("跨档转换: " + rep.blocked_reason);
        return result;
    }
    if (!assembled) {
        rep.status = ConvertStatus::kAssemblyFailed;
        rep.blocked_reason = "R2004 容器装配器拒绝（源不合形 / 无数据节）";
        diags.Info("跨档转换: " + rep.blocked_reason);
        return result;
    }
    if (!PatchSignature(&*assembled, target)) {
        rep.status = ConvertStatus::kAssemblyFailed;
        rep.blocked_reason = "产物签名补丁失败（目标档签名不是 6 字符？）";
        return result;
    }

    rep.status = ConvertStatus::kConverted;
    rep.output_bytes = assembled->size();
    diags.Info("跨档转换: " + std::string(VersionSignature(rep.source)) + " → " +
               std::string(VersionSignature(target)) + "，" + std::to_string(rep.frames_reencoded) +
               "/" + std::to_string(rep.frames_total) + " 帧重编码，" +
               std::to_string(rep.source_bytes) + "→" + std::to_string(rep.output_bytes) + " 字节");
    result.bytes = std::move(*assembled);
    return result;
}

}
