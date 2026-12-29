#include "dwg/api/convert.hpp"
#include "utf8_path.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <cstdlib>
#include <utility>
#include <atomic>
#include <chrono>
#include <cstdint>

#if defined(_WIN32)
#include <process.h>
#endif

#include "dwg/api/database.hpp"
#include "dwg/core/format/version_conversion.hpp"
#include "dwg/core/objects/block_header_owned_repair.hpp"

namespace dwg::api {
namespace {

std::string MakeVerifyTempName(const std::string& tag) {
    static std::atomic<std::uint64_t> sequence{0};
    const auto n = sequence.fetch_add(1, std::memory_order_relaxed);
    const auto ticks = static_cast<std::uint64_t>(
        std::chrono::high_resolution_clock::now().time_since_epoch().count());
    std::uint64_t pid = 0;
#if defined(_WIN32)
    pid = static_cast<std::uint64_t>(::_getpid());
#else
    pid = static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(&n));
#endif
    return "dwg_convert_verify_" + tag + "_" + std::to_string(pid) + "_" +
           std::to_string(ticks) + "_" + std::to_string(n) + ".dwg";
}

using path_io::ReadWhole;
using path_io::WriteWhole;

bool OpenBytes(const std::vector<std::uint8_t>& bytes, const std::string& tag,
               std::unique_ptr<Database>* db, std::string* why, std::string* temp_path) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const auto dir = fs::temp_directory_path(ec);
    if (ec) {
        *why = "取临时目录失败";
        return false;
    }
    auto path = dir / MakeVerifyTempName(tag);
    const auto u8 = path.u8string();
    const std::string path_utf8(reinterpret_cast<const char*>(u8.data()), u8.size());
    if (!WriteWhole(path_utf8, bytes)) {
        *why = "自证临时件写不出";
        return false;
    }
    *temp_path = path_utf8;

    const auto remove_temp = [&path_utf8]() {
        std::error_code rm_ec;
        (void)std::filesystem::remove(path_io::Utf8Path(path_utf8), rm_ec);
    };
    const auto rc = Database::TryOpen(*temp_path, *db);

    if (rc != Result::kOk) {
        remove_temp();
        *why = std::string("产物重开失败: ") + std::string(ResultName(rc));
        return false;
    }
    if (*db == nullptr) {
        remove_temp();
        *why = "产物重开后数据库为空";
        return false;
    }
    return true;
}

bool CheckProductAgainst(Database& product, Database& origin, DwgVersion target,
                         std::string* gap) {
    if (product.Version() != target) {
        *gap = "产物版本签名与目标档不符";
        return false;
    }
    if (product.DiagnosticSummary().errors != 0) {

        std::string first;
        for (const auto& entry : product.DiagnosticEntries()) {
            if (entry.level != Database::DiagnosticLevel::kError) continue;
            first = entry.text;
            break;
        }
        *gap = "产物诊断有 " + std::to_string(product.DiagnosticSummary().errors) + " 条 error";
        if (!first.empty()) *gap += "（首条：" + first + "）";
        return false;
    }

    if (product.EntityCount() != origin.EntityCount()) {
        *gap = "实体数不守恒（源=" + std::to_string(origin.EntityCount()) + " 产物=" +
               std::to_string(product.EntityCount()) +
               "）—— 非实体对象缺少跨档对称写器，本仓不产出会在目标档丢内容的图";
        return false;
    }
    return true;
}

bool VerifyConvertedBytesPair(const std::vector<std::uint8_t>& source_bytes,
                              const std::vector<std::uint8_t>& product_bytes,
                              DwgVersion target, std::string* gap) {
    std::unique_ptr<Database> product;
    std::string product_path;
    if (!OpenBytes(product_bytes, "product", &product, gap, &product_path)) return false;

    std::error_code ec;
    std::filesystem::remove(path_io::Utf8Path(product_path), ec);

    std::unique_ptr<Database> origin;
    std::string origin_path;
    if (!OpenBytes(source_bytes, "source", &origin, gap, &origin_path)) return false;
    std::filesystem::remove(path_io::Utf8Path(origin_path), ec);

    return CheckProductAgainst(*product, *origin, target, gap);
}

}

const char* ConvertResultName(ConvertResult r) noexcept {
    switch (r) {
        case ConvertResult::kOk: return "ok";
        case ConvertResult::kReadFailed: return "read-failed";
        case ConvertResult::kBuildFailed: return "build-failed";
        case ConvertResult::kWriteFailed: return "write-failed";
        case ConvertResult::kVerifyFailed: return "verify-failed";
    }
    return "unknown";
}

ConvertOutcome ConvertVersionBytes(const std::vector<std::uint8_t>& source, DwgVersion target,
                                   std::vector<std::uint8_t>* out) {
    ConvertOutcome result;
    if (out == nullptr) {
        result.detail = "输出缓冲为空";
        return result;
    }
    dwg::core::Diagnostics diags;
    dwg::core::ConvertStats stats;
    const auto core_target = static_cast<dwg::core::DwgVersion>(target);
    if (!dwg::core::TryConvertVersion(source, core_target, out, diags, &stats)) {
        result.result = ConvertResult::kBuildFailed;
        result.detail = "转换失败（" + std::to_string(diags.Count()) + " 条诊断）\n" +
                        diags.ToText();
        return result;
    }

    if (diags.HasErrors()) {
        result.result = ConvertResult::kBuildFailed;
        result.detail = "转换期间产生 error 诊断（" +
                        std::to_string(diags.CountOf(dwg::core::DiagnosticSeverity::kError)) +
                        " 条）\n" + diags.ToText();
        return result;
    }
    result.result = ConvertResult::kOk;
    result.frames_reencoded = stats.frames_reencoded;
    result.frames_carried = stats.frames_carried;
    result.frames_rejected = stats.frames_rejected;
    result.frames_total = stats.frames_total;
    result.cross_family_carried = stats.cross_family_carried;
    result.cross_family_by_type = stats.cross_family_by_type;
    result.prune = stats.prune;
    result.prune_appid = stats.prune_appid;
    result.prune_xrecord = stats.prune_xrecord;
    result.prune_dict = stats.prune_dict;
    result.sections_reencoded = stats.sections_reencoded;
    result.sections_carried = stats.sections_carried;
    result.sections_dropped = stats.sections_dropped;
    result.notes = stats.notes;
    result.detail = "源 " + std::to_string(source.size()) + " 字节 → 产物 " +
                    std::to_string(out->size()) + " 字节";

    if (target == DwgVersion::kAc1027 || target == DwgVersion::kAc1032) {
        core::Diagnostics repair_diags;
        auto repaired = core::objects::RepairBlockOwnedDuplicates(*out, repair_diags);
        if (repaired && repaired->changed) {
            *out = std::move(repaired->bytes);
            result.notes.push_back("BLOCK_HEADER owned 去重 " +
                                   std::to_string(repaired->duplicates_removed) + " 项");
        }
    }

    std::string gap;
    if (!VerifyConvertedBytesPair(source, *out, target, &gap)) {
        result.result = ConvertResult::kVerifyFailed;
        result.detail = gap;

        for (const auto& note : result.notes) {
            if (note.rfind("跨版本转换：跨帧头族原样搬运", 0) == 0) {
                result.detail += "｜根因：" + note;
                break;
            }
        }

        {
            const auto warn_count = diags.CountOf(dwg::core::DiagnosticSeverity::kWarning);
            if (warn_count > 0) {
                result.detail += "｜构建期 warn " + std::to_string(warn_count) +
                                 " 条（前 8 条）：";
                int shown = 0;
                for (const auto& entry : diags.Items()) {
                    if (entry.severity != dwg::core::DiagnosticSeverity::kWarning) continue;
                    if (shown++ >= 8) break;
                    result.detail += "\n  [warn] " + entry.message;
                }
            }
        }
        if (const char* keep = std::getenv("DWG_CONVERT_KEEP_PRODUCT"); keep != nullptr) {
            (void)WriteWhole(keep, *out);
            result.detail += std::string("（诊断产物已写出: ") + keep + "）";
        }
    }
    return result;
}

ConvertOutcome ConvertVersionFile(const std::string& source_path, const std::string& out_path,
                                  DwgVersion target) {
    std::vector<std::uint8_t> source;
    if (!ReadWhole(source_path, source)) {
        ConvertOutcome result;
        result.result = ConvertResult::kReadFailed;
        result.detail = "读不进源文件: " + source_path;
        return result;
    }
    std::vector<std::uint8_t> built;
    auto result = ConvertVersionBytes(source, target, &built);
    if (result.result != ConvertResult::kOk) return result;

    if (!WriteWhole(out_path, built)) {
        result.result = ConvertResult::kWriteFailed;
        result.detail = "写不进产物: " + out_path;
        return result;
    }
    return result;
}

}
