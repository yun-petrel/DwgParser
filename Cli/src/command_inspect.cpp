#include "commands.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "args.hpp"
#include "text_encoding.hpp"
#include "dwg/api/database.hpp"
#include "dwg/core/io/atomic_write.hpp"

namespace dwg_cli {
namespace {

std::string HexHandle(std::uint64_t h) {
    std::ostringstream os;
    os << std::hex << std::nouppercase << h;
    return os.str();
}

std::string LowerAscii(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

std::unique_ptr<dwg::api::Database> OpenForInspect(const std::string& path) {
    std::unique_ptr<dwg::api::Database> db;
    const auto rc = dwg::api::Database::TryOpen(path, db);

    if (rc == dwg::api::Result::kOk) return db;
    std::cerr << "LOAD_FAIL " << path << ' ' << dwg::api::ResultName(rc) << '\n';
    return nullptr;
}

std::vector<const char*> RunnableOpsFor(const dwg::api::EntityInfo& e) {
    std::vector<const char*> ops;
    if (e.type == "Text" || e.type == "MText") ops.push_back("setText");
    if (e.type == "Attrib") ops.push_back("setAttrib");
    ops.push_back("delete");
    if (e.type == "Table") {
        ops.push_back("setTableCell");
        ops.push_back("transplantTable");
        ops.push_back("setTableRowCount");
        ops.push_back("addTableEmptyRows");
        ops.push_back("addTableEmptyColumns");
        ops.push_back("removeTableRowsAt");
    }
    ops.push_back("setLayer");
    return ops;
}

}

int RunInspect(const Invocation& inv) {
    const auto db = OpenForInspect(inv.input);
    if (db == nullptr) return kExitFailure;
    const auto out_path = inv.Value("--inspect");
    if (!out_path || out_path->empty()) {
        std::cerr << "错误: --inspect 缺输出路径\n";
        return kExitUsage;
    }
    const auto kind_filter = inv.Value("--kind");
    const auto contains_filter = inv.Value("--contains");
    int limit = 0;
    if (inv.Has("--limit")) {
        try {
            limit = std::stoi(*inv.Value("--limit"));
        } catch (...) {
            limit = 0;
        }
    }

    std::vector<const dwg::api::EntityInfo*> matched;
    const auto& entities = db->Entities();
    for (const auto& e : entities) {
        if (kind_filter && LowerAscii(e.type) != LowerAscii(*kind_filter)) continue;
        if (contains_filter &&
            LowerAscii(e.text).find(LowerAscii(*contains_filter)) == std::string::npos) {
            continue;
        }
        matched.push_back(&e);
    }
    std::sort(matched.begin(), matched.end(),
              [](const dwg::api::EntityInfo* a, const dwg::api::EntityInfo* b) {
                  return a->handle < b->handle;
              });
    std::size_t total_matched = matched.size();
    if (limit > 0 && matched.size() > static_cast<std::size_t>(limit)) {
        matched.resize(static_cast<std::size_t>(limit));
    }

    std::ostringstream os;
    os << "{\n";
    os << "  \"contract\": \"dwginspect-cpp/1\",\n";
    std::string file_key = inv.input;
    for (char& c : file_key)
        if (c == '\\') c = '/';
    os << "  \"file\": \"" << JsonEscape(file_key) << "\",\n";
    os << "  \"version\": \"" << JsonEscape(db->VersionName()) << "\",\n";
    const std::uint64_t decoded = db->ObjectsDecoded();
    const std::uint64_t seen = db->ObjectsSeen();
    const std::uint64_t undecoded = seen > decoded ? seen - decoded : 0;
    os << "  \"decodedRecords\": " << decoded << ",\n";
    os << "  \"undecodedRecords\": " << undecoded << ",\n";
    os << "  \"refsComplete\": " << (undecoded == 0 ? "true" : "false") << ",\n";
    os << "  \"candidates\": [\n";
    for (std::size_t i = 0; i < matched.size(); ++i) {
        const auto& e = *matched[i];
        os << "    {\"handle\": \"" << HexHandle(e.handle) << "\", \"kind\": \""
           << JsonEscape(e.type) << "\", \"text\": \"" << JsonEscape(e.text)
           << "\", \"ops\": [";
        const auto ops = RunnableOpsFor(e);
        for (std::size_t k = 0; k < ops.size(); ++k) {
            os << '"' << ops[k] << '"' << (k + 1 < ops.size() ? ", " : "");
        }
        os << "]}" << (i + 1 < matched.size() ? "," : "") << '\n';
    }
    os << "  ]\n";
    os << "}\n";

    dwg::core::io::WriteFailure failure = dwg::core::io::WriteFailure::kNone;
    if (!dwg::core::io::WriteText(*out_path, os.str(), &failure)) {
        if (failure == dwg::core::io::WriteFailure::kOpenTemp) {
            std::cerr << "错误: 无法写入 " << *out_path << '\n';
        } else {
            std::cerr << "错误: 写入失败 " << *out_path << '\n';
        }
        return kExitFailure;
    }
    std::cout << "候选 " << matched.size() << " 枚（已解码 " << decoded << " / 未解码 "
              << undecoded << "）→ " << *out_path << '\n';
    if (limit > 0 && total_matched > matched.size()) {
        std::cout << "  （--limit=" << limit << " 截断；共 " << total_matched << " 枚候选）\n";
    }
    return kExitSuccess;
}

}
