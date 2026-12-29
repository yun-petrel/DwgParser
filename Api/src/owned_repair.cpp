#include "dwg/api/owned_repair.hpp"

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/objects/block_header_owned_repair.hpp"

#include "utf8_path.hpp"

namespace dwg::api {
namespace {

std::string Hex(std::uint64_t v) {
    std::string s;
    do {
        s.insert(s.begin(), "0123456789ABCDEF"[v & 0xF]);
        v >>= 4;
    } while (v != 0);
    return s;
}

bool SignatureInScope(const std::vector<std::uint8_t>& bytes) {
    if (bytes.size() < 6) return false;
    const std::string sig(reinterpret_cast<const char*>(bytes.data()), 6);
    return sig == "AC1024" || sig == "AC1027" || sig == "AC1032";
}

}

const char* OwnedRepairResultName(OwnedRepairResult r) noexcept {
    switch (r) {
        case OwnedRepairResult::kOk: return "ok";
        case OwnedRepairResult::kVersionUnsupported: return "version-unsupported";
        case OwnedRepairResult::kReadFailed: return "read-failed";
        case OwnedRepairResult::kBuildFailed: return "build-failed";
        case OwnedRepairResult::kWriteFailed: return "write-failed";
    }
    return "unknown";
}

OwnedRepairResult WriteOwnedRepairedFile(const std::string& source_path,
                                         const std::string& out_path, std::string* out_detail,
                                         OwnedRepairInfo* out_info) {
    std::vector<std::uint8_t> source;
    if (!path_io::ReadWhole(source_path, source) || source.empty()) {
        if (out_detail != nullptr) *out_detail = "源读不进或为空: " + source_path;
        return OwnedRepairResult::kReadFailed;
    }
    if (!SignatureInScope(source)) {
        if (out_detail != nullptr)
            *out_detail = "版本不在射程（仅 AC1024/AC1027/AC1032 同档）";
        return OwnedRepairResult::kVersionUnsupported;
    }

    dwg::core::Diagnostics diags;
    auto repaired = dwg::core::objects::RepairBlockOwnedDuplicates(source, diags);
    if (!repaired) {
        const std::string why = diags.ToText();
        if (out_detail != nullptr)
            *out_detail = "帧级修补被拒（宁拒不写）：" + (why.empty() ? std::string("无诊断") : why);
        return OwnedRepairResult::kBuildFailed;
    }
    if (!path_io::WriteWhole(out_path, repaired->bytes)) {
        if (out_detail != nullptr) *out_detail = "产物落盘失败: " + out_path;
        return OwnedRepairResult::kWriteFailed;
    }

    if (out_info != nullptr) {
        out_info->changed = repaired->changed;
        out_info->frames_scanned = repaired->frames_scanned;
        out_info->duplicates_removed = repaired->duplicates_removed;
        out_info->source_bytes = source.size();
        out_info->product_bytes = repaired->bytes.size();
    }
    if (out_detail != nullptr) {
        std::string text = "BLOCK_HEADER 帧 " + std::to_string(repaired->frames_scanned) +
                           " 枚；删重复 owned 引用 " +
                           std::to_string(repaired->duplicates_removed) + " 条；" +
                           std::to_string(source.size()) + "→" +
                           std::to_string(repaired->bytes.size()) + " 字节";
        for (const auto& f : repaired->frames) {
            if (f.removed.empty()) continue;
            text += "\n  帧 h=" + Hex(f.handle) + " num_owned " +
                    std::to_string(f.num_owned_before) + "→" +
                    std::to_string(f.num_owned_after) + " 帧长 " +
                    std::to_string(f.bytes_before) + "→" + std::to_string(f.bytes_after);
            for (const auto& e : f.removed) {
                text += "\n    删 owned index=" + std::to_string(e.index) +
                        "（首现 index=" + std::to_string(e.first_index) + "）h=" +
                        Hex(e.handle);
            }
        }
        if (!repaired->changed) text += "\n  无重复 owned 引用 ⇒ 产物与源逐字节相同（同档恒等）";
        *out_detail = std::move(text);
    }
    return OwnedRepairResult::kOk;
}

}
