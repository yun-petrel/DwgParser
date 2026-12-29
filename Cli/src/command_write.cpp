#include "commands.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "dwg/api/convert.hpp"
#include "dwg/api/database.hpp"
#include "dwg/api/edit_ops_apply.hpp"
#include "dwg/api/owned_repair.hpp"
#include "dwg/api/version.hpp"
#include "dwg/api/write_export.hpp"
#include "dwg/core/io/atomic_write.hpp"
#include "ops_json.hpp"
#include "text_encoding.hpp"

namespace dwg_cli {
namespace {

std::string HexHandle(std::uint64_t h) {
    static const char* kDigits = "0123456789abcdef";
    if (h == 0) return "0";
    std::string s;
    while (h != 0) {
        s.insert(s.begin(), kDigits[h & 0xF]);
        h >>= 4;
    }
    return s;
}

std::string ConvertDefaultOutPath(const std::string& input, const std::string& token) {
    const std::filesystem::path src(dwg_cli::Utf8ToWide(input));
    std::wstring name = src.stem().wstring();
    name += L"_converted_";
    name += dwg_cli::Utf8ToWide(token);
    name += src.extension().wstring();
    const std::wstring out = (src.parent_path() / name).wstring();
    return dwg_cli::WideToUtf8(out.c_str());
}

bool ParseEditAttrSpec(const std::string& spec, dwg::api::EditOp* op, std::string* err) {
    const auto eq = spec.find('=');
    const auto tilde = spec.find('~');
    std::string head = eq != std::string::npos
                           ? spec.substr(0, eq)
                           : (tilde != std::string::npos ? spec.substr(0, tilde) : spec);
    const auto first = head.find_first_not_of(" \t");
    const auto last = head.find_last_not_of(" \t");
    head = first == std::string::npos ? std::string() : head.substr(first, last - first + 1);

    bool has_text = false;
    bool has_tag = false;
    std::string text;
    std::string tag;
    if (eq != std::string::npos) {
        const std::string rest = spec.substr(eq + 1);
        const auto t2 = rest.find('~');
        text = t2 != std::string::npos ? rest.substr(0, t2) : rest;
        has_text = true;
        if (t2 != std::string::npos) {
            tag = rest.substr(t2 + 1);
            has_tag = true;
        }
    } else if (tilde != std::string::npos) {
        tag = spec.substr(tilde + 1);
        has_tag = true;
    }
    if (!has_text && !has_tag) {
        *err = "语法应为 <句柄>[=<新文本>][~<新标记>]，实到「" + spec + "」";
        return false;
    }
    if (head.empty() || head.size() > 16 ||
        head.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) {
        *err = "句柄不是十六进制:「" + head + "」";
        return false;
    }
    op->kind = dwg::api::EditOp::Kind::kSetAttrib;
    op->target = std::stoull(head, nullptr, 16);
    op->has_text = has_text;
    op->text = text;
    op->has_tag = has_tag;
    op->tag = tag;
    return true;
}

std::string SlashPath(const std::string& p) {
    std::string out = p;
    for (char& c : out)
        if (c == '\\') c = '/';
    return out;
}

const char* OutcomeStatusName(const dwg::api::OpOutcome& o) {
    switch (o.status) {
        case dwg::api::OpOutcome::Status::kApplied: return "Applied";
        case dwg::api::OpOutcome::Status::kRejected: return "Rejected";
        case dwg::api::OpOutcome::Status::kUnapplied: return "Unapplied";
    }
    return "Unapplied";
}

void WriteOpsReport(const std::string& report_path, const std::string& input,
                    const dwg::api::Database& source, const std::string& out_path,
                    std::uint64_t product_bytes, const dwg::api::EditOpsResult& result,
                    std::size_t entities_after, int objects_after,
                    const std::vector<dwg::api::EditOp>& ops) {
    std::ostringstream os;
    os << "{\n";
    os << "  \"contract\": \"dwgreport-cpp/1\",\n";
    os << "  \"source\": \"" << JsonEscape(SlashPath(input)) << "\",\n";
    os << "  \"sourceVersion\": \"" << JsonEscape(source.VersionName()) << "\",\n";
    os << "  \"sourceBytes\": " << source.FileSize() << ",\n";
    os << "  \"product\": \"" << JsonEscape(SlashPath(out_path)) << "\",\n";
    os << "  \"productBytes\": " << product_bytes << ",\n";
    os << "  \"written\": " << (result.written ? "true" : "false") << ",\n";
    const std::size_t entities_before = source.EntityCount();
    const std::size_t after = result.written ? entities_after : entities_before;
    const int decoded_records = source.ObjectsDecoded();
    const int undecoded_records = source.ObjectsSeen() - decoded_records;
    os << "  \"counts\": {\n";
    os << "    \"entitiesBefore\": " << entities_before << ",\n";
    os << "    \"entitiesAfter\": " << after << ",\n";
    os << "    \"objectsBefore\": " << source.ObjectsSeen() << ",\n";
    os << "    \"objectsAfter\": " << (result.written ? objects_after : source.ObjectsSeen()) << ",\n";
    os << "    \"walkErrors\": " << source.ObjectErrors() << ",\n";
    os << "    \"added\": "
       << (result.written ? result.added_handles.size() : std::size_t{0}) << ",\n";
    os << "    \"deleted\": "
       << (result.written ? result.deleted_handles.size() : std::size_t{0}) << "\n";
    os << "  },\n";

    os << "  \"referenceCoverage\": {\n";
    os << "    \"decodedRecords\": " << decoded_records << ",\n";
    os << "    \"undecodedRecords\": " << undecoded_records << ",\n";
    os << "    \"refsComplete\": " << (undecoded_records == 0 ? "true" : "false") << "\n";
    os << "  },\n";
    os << "  \"outcomes\": [\n";
    for (std::size_t i = 0; i < result.outcomes.size(); ++i) {
        const auto& o = result.outcomes[i];

        std::uint64_t shown_handle = o.handle;
        if (shown_handle == 0) {
            const std::size_t k = o.index < ops.size() ? o.index : i;
            if (k < ops.size()) shown_handle = ops[k].target;
        }
        os << "    {\"index\": " << o.index << ", \"op\": \"" << JsonEscape(o.op_name)
           << "\", \"handle\": \"" << HexHandle(shown_handle) << "\", \"status\": \""
           << OutcomeStatusName(o) << "\", \"verified\": " << (o.verified ? "true" : "false")
           << ", \"reason\": "
           << (o.reason.empty() ? std::string("null") : "\"" + JsonEscape(o.reason) + "\"")
           << "}" << (i + 1 < result.outcomes.size() ? "," : "") << '\n';
    }
    os << "  ]\n";
    os << "}\n";

    dwg::core::io::WriteFailure failure = dwg::core::io::WriteFailure::kNone;
    if (dwg::core::io::WriteText(report_path, os.str(), &failure)) return;
    if (failure == dwg::core::io::WriteFailure::kOpenTemp) {
        std::cerr << "REPORT_FAIL 报告写不进: " << report_path << '\n';
    } else {
        std::cerr << "REPORT_FAIL 报告写入不完整: " << report_path << '\n';
    }
}

std::optional<std::vector<dwg::api::EntityGeometryEdit>> AssembleEdits(const Invocation& inv) {
    std::vector<dwg::api::EntityGeometryEdit> edits;
    std::map<std::uint64_t, std::size_t> index;
    for (const auto& spec : inv.Values("--edit")) {
        const auto colon = spec.find(':');
        const auto eq = spec.find('=', colon + 1);
        const auto handle = std::stoull(spec.substr(0, colon), nullptr, 16);
        const auto field = spec.substr(colon + 1, eq - colon - 1);
        const auto value = spec.substr(eq + 1);
        auto it = index.find(handle);
        if (it == index.end()) {
            it = index.emplace(handle, edits.size()).first;
            dwg::api::EntityGeometryEdit e;
            e.handle = handle;
            edits.push_back(std::move(e));
        }
        if (dwg::api::IsTextValuedEditField(field)) {
            edits[it->second].strings[field] = value;
        } else if (dwg::api::IsVertexValuedEditField(field)) {
            dwg::api::VertexEditOp op;
            std::string verr;
            if (!dwg::api::ParseVertexEditField(field, value, &op, &verr)) {
                std::cerr << "BAD_ARG --edit " << verr << ": " << spec << '\n';
                return std::nullopt;
            }
            edits[it->second].vertex_ops.push_back(std::move(op));
        } else {
            edits[it->second].scalars[field] = std::stod(value);
        }
    }
    return edits;
}

}

namespace {

int RunConvertCrossVersion(const Invocation& inv, const std::string& out_path,
                           dwg::api::DwgVersion src_version, dwg::api::DwgVersion target) {
    const auto result = dwg::api::ConvertVersionFile(inv.input, out_path, target);
    if (result.result != dwg::api::ConvertResult::kOk) {
        std::cerr << "CONVERT_FAIL " << dwg::api::ConvertResultName(result.result);
        if (!result.detail.empty()) std::cerr << ' ' << result.detail;
        std::cerr << '\n';
        return kExitFailure;
    }

    std::cerr << "frames: reencoded=" << result.frames_reencoded
              << " carried=" << result.frames_carried
              << " rejected=" << result.frames_rejected
              << " total=" << result.frames_total
              << " cross_family_carried=" << result.cross_family_carried << '\n';
    std::cerr << "sections: reencoded=" << result.sections_reencoded
              << " carried=" << result.sections_carried
              << " dropped=" << result.sections_dropped << '\n';
    std::cerr << "prune=" << result.prune << " appid=" << result.prune_appid
              << " xrecord=" << result.prune_xrecord << " dict=" << result.prune_dict << '\n';
    for (const auto& note : result.notes) std::cerr << "[note] " << note << '\n';
    std::unique_ptr<dwg::api::Database> product;
    (void)dwg::api::Database::TryOpen(out_path, product);
    std::cout << "CONVERT " << inv.input << " -> " << out_path << " ("
              << dwg::api::ToSignatureString(src_version) << " -> "
              << dwg::api::ToSignatureString(target) << ") entities="
              << (product != nullptr ? product->EntityCount() : 0) << '\n';
    std::cout << "WROTE " << out_path << '\n';
    return kExitSuccess;
}

}

int RunWrite(const Invocation& inv) {

    std::string out_path;
    if (const auto p = inv.Value("--out"); p.has_value() && !p->empty()) {
        out_path = *p;
    } else if (inv.Has("--convert")) {
        out_path = ConvertDefaultOutPath(inv.input, *inv.Value("--convert"));
    } else {
        std::cerr << "BAD_ARG missing-value --out\n";
        return kExitUsage;
    }

    if (inv.Has("--repair-block-owned")) {
        std::string detail;
        dwg::api::OwnedRepairInfo info;
        const auto rc = dwg::api::WriteOwnedRepairedFile(inv.input, out_path, &detail, &info);
        if (rc != dwg::api::OwnedRepairResult::kOk) {
            std::cerr << "REPAIR_FAIL " << dwg::api::OwnedRepairResultName(rc);
            if (!detail.empty()) std::cerr << ' ' << detail;
            std::cerr << '\n';
            return kExitFailure;
        }
        std::cout << "REPAIR " << inv.input << " -> " << out_path
                  << " frames=" << info.frames_scanned << " removed=" << info.duplicates_removed
                  << " changed=" << (info.changed ? "true" : "false") << '\n';
        if (!detail.empty()) std::cout << detail << '\n';
        std::cout << "WROTE " << out_path << '\n';
        return kExitSuccess;
    }

    if (inv.Has("--convert")) {
        dwg::api::DwgVersion target{};
        if (!dwg::api::TryParseVersion(*inv.Value("--convert"), target)) {
            std::cerr << "BAD_ARG bad-value --convert\n";
            return kExitUsage;
        }
        std::unique_ptr<dwg::api::Database> src;
        const auto open_rc = dwg::api::Database::TryOpen(inv.input, src);

        if (open_rc != dwg::api::Result::kOk) {
            std::cerr << "LOAD_FAIL " << inv.input << ' ' << dwg::api::ResultName(open_rc) << '\n';
            return kExitFailure;
        }
        const auto src_version = src->Version();
        std::cout << "源文件: " << inv.input << '\n'
                  << "源版本: " << dwg::api::ToSignatureString(src_version) << " ("
                  << dwg::api::GetVersionName(src_version) << ")\n"
                  << "目标版本: " << dwg::api::ToSignatureString(target) << " ("
                  << dwg::api::GetVersionName(target) << ")\n"
                  << "输出文件: " << out_path << '\n';
        if (src_version != target) {

            if (inv.Has("--edit") || inv.Has("--ops") || inv.Has("--edit-attr")) {
                std::cerr << "BAD_ARG 跨档 --convert 不与 --edit/--ops/--edit-attr 同用"
                             "（编辑参只在同档重建生效；跨档请分两趟：先同档改值再转档）\n";
                return kExitUsage;
            }

            return RunConvertCrossVersion(inv, out_path, src_version, target);
        }

        if (const auto spec = inv.Value("--edit-attr"); spec.has_value() && !spec->empty()) {
            dwg::api::EditOp op;
            std::string err;
            if (!ParseEditAttrSpec(*spec, &op, &err)) {
                std::cerr << "BAD_ARG --edit-attr " << err << '\n';
                return kExitUsage;
            }
            const auto result = dwg::api::ApplyEditOpsFile(inv.input, out_path, {op});
            if (!result.written) {
                for (const auto& o : result.outcomes)
                    if (!o.applied)
                        std::cerr << "REJECT " << o.op_name << " h=" << HexHandle(o.handle) << ' '
                                  << o.reason << '\n';
                std::cerr << "OPS_FAIL " << result.detail << '\n';
                return kExitFailure;
            }
            std::cout << "ATTR h=" << HexHandle(op.target) << " 已改写\n";
            std::cout << "WROTE " << out_path << '\n';
            return kExitSuccess;
        }

    }

    const auto ops_path = inv.Value("--ops");
    if (ops_path && !ops_path->empty()) {
        std::ifstream in(dwg_cli::Utf8ToWide(*ops_path), std::ios::binary);
        if (!in) {
            std::cerr << "NO_FILE " << *ops_path << '\n';
            return kExitUsage;
        }
        const std::string text((std::istreambuf_iterator<char>(in)),
                               std::istreambuf_iterator<char>());
        std::vector<dwg::api::EditOp> ops;
        std::string err;
        if (!TryAssembleOpsJson(text, &ops, &err)) {
            std::cerr << "BAD_OPS " << err << '\n';
            return kExitUsage;
        }

        std::unique_ptr<dwg::api::Database> source;
        const auto report_path = inv.Value("--report");
        if (report_path && !report_path->empty()) {
            const auto src_rc = dwg::api::Database::TryOpen(inv.input, source);

            if (src_rc != dwg::api::Result::kOk) {
                std::cerr << "LOAD_FAIL " << inv.input << ' '
                          << dwg::api::ResultName(src_rc) << '\n';
                return kExitFailure;
            }
        }
        const auto result = dwg::api::ApplyEditOpsFile(inv.input, out_path, ops);
        std::size_t entities_after = 0;
        int objects_after = 0;
        std::uint64_t product_bytes = 0;
        bool verify_ok = true;
        if (result.written) {
            if (report_path && !report_path->empty() && source != nullptr) {

                std::unique_ptr<dwg::api::Database> product;
                const auto prc = dwg::api::Database::TryOpen(out_path, product);

                if (prc != dwg::api::Result::kOk) {
                    std::cerr << "OPS_VERIFY_FAIL 产物重开失败: " << out_path << '\n';
                    verify_ok = false;
                } else {
                    entities_after = product->EntityCount();
                    objects_after = product->ObjectsSeen();
                    if (product->DiagnosticSummary().errors != 0) {
                        for (const auto& d : product->Diagnostics())
                            std::cerr << "[诊断] " << d << '\n';
                        std::cerr << "OPS_VERIFY_FAIL 产物诊断有错\n";
                        verify_ok = false;
                    }
                }
            }
            std::error_code ec;
            const auto sz =
                std::filesystem::file_size(dwg_cli::Utf8ToWide(out_path), ec);
            if (!ec) product_bytes = sz;
        }
        if (report_path && !report_path->empty() && source != nullptr) {
            WriteOpsReport(*report_path, inv.input, *source, out_path, product_bytes,
                           result, entities_after, objects_after, ops);
        }
        if (!result.written) {
            for (const auto& o : result.outcomes) {
                if (!o.applied) {
                    std::cerr << "OP#" << o.index << ' ' << o.op_name << " REJECTED "
                              << o.reason << '\n';
                }
            }
            std::cerr << "OPS_FAIL " << result.detail << '\n';
            return kExitFailure;
        }
        if (!verify_ok) return kExitFailure;
        std::cout << "OPS " << inv.input << " -> " << out_path << " added="
                  << result.added_handles.size() << " deleted="
                  << result.deleted_handles.size() << '\n';
        std::cout << "WROTE " << out_path << '\n';
        return kExitSuccess;
    }

    const auto edits_opt = AssembleEdits(inv);
    if (!edits_opt.has_value()) return kExitUsage;
    const auto& edits = *edits_opt;

    std::string detail;
    const auto rc = edits.empty()
                        ? dwg::api::WriteSameContentFile(inv.input, out_path, &detail)
                        : dwg::api::WriteEditedFile(inv.input, out_path, edits, &detail);
    if (rc != dwg::api::WriteResult::kOk) {

        std::cerr << "WRITE_FAIL " << dwg::api::WriteResultName(rc);
        if (!detail.empty()) std::cerr << ' ' << detail;
        std::cerr << '\n';
        return kExitFailure;
    }

    std::cout << "写出完成: " << out_path << '\n';
    if (!edits.empty()) std::cout << "  改值 " << edits.size() << " 枚实体\n";
    if (!detail.empty()) std::cout << "  " << detail << '\n';
    return kExitSuccess;
}

}
