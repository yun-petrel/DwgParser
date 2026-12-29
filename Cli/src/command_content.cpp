#include "commands.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "dwg/core/io/atomic_write.hpp"

#include "args.hpp"
#include "text_encoding.hpp"
#include "dwg/api/database.hpp"

namespace dwg_cli {
namespace {

std::unique_ptr<dwg::api::Database> OpenForContent(const std::string& path) {
    std::unique_ptr<dwg::api::Database> db;
    const auto rc = dwg::api::Database::TryOpen(path, db);

    if (rc == dwg::api::Result::kOk) return db;
    std::cerr << "LOAD_FAIL " << path << ' ' << dwg::api::ResultName(rc) << '\n';
    return nullptr;
}

std::string GroupDigits(std::uint64_t n) {
    std::string raw = std::to_string(n);
    std::string out;
    for (std::size_t i = 0; i < raw.size(); ++i) {
        if (i > 0 && (raw.size() - i) % 3 == 0) out.push_back(',');
        out.push_back(raw[i]);
    }
    return out;
}

void NoteTruncated(const std::string& label, std::size_t total, std::size_t cap) {
    if (total > cap)
        std::cout << "  （" << label << "）当前 " << cap << " 条 / 共 " << total
                  << " 条（全部清单 --json）。\n";
}

void PrintSectionHead(const char* title) {
    std::cout << '\n' << title << '\n' << std::string(72, '-') << '\n';
}

std::string FmtCoord(double v) {
    const double r = std::round(v * 1e6) / 1e6;
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.6f", r);
    std::string s(buf);
    while (s.size() > 1 && s.back() == '0') s.pop_back();
    if (!s.empty() && s.back() == '.') s.pop_back();
    if (s == "-0") s = "0";
    return s;
}

bool AtomicWriteBytes(const std::string& path, const std::vector<std::uint8_t>& bytes,
                      std::string& err) {
    dwg::core::io::WriteFailure failure = dwg::core::io::WriteFailure::kNone;
    if (dwg::core::io::WriteWhole(path, bytes, &failure)) return true;
    switch (failure) {
        case dwg::core::io::WriteFailure::kOpenTemp:
            err = "cannot open " + path + ".tmp";
            break;
        case dwg::core::io::WriteFailure::kWriteTemp:
        case dwg::core::io::WriteFailure::kCloseTemp:
            err = "write failed " + path + ".tmp";
            break;
        case dwg::core::io::WriteFailure::kRename:
            err = "rename failed " + path;
            break;
        case dwg::core::io::WriteFailure::kNone:
            err = "write failed " + path;
            break;
    }
    return false;
}

}

int RunStrings(const Invocation& inv) {
    const auto db = OpenForContent(inv.input);
    if (db == nullptr) return kExitFailure;

    const auto all = db->ExtractStrings();
    std::vector<const dwg::api::Database::StringHit*> ordered;
    ordered.reserve(all.size());
    for (const auto& s : all) ordered.push_back(&s);
    auto rank_of = [](const std::string& kind) {
        if (kind == "ClassName") return 0;
        if (kind == "FontRef") return 1;
        if (kind == "Path") return 2;
        if (kind == "SymbolTable") return 3;
        return 4;
    };
    std::stable_sort(ordered.begin(), ordered.end(),
                     [&](const auto* a, const auto* b) {
                         const int ra = rank_of(a->kind), rb = rank_of(b->kind);
                         if (ra != rb) return ra < rb;
                         return a->value.size() > b->value.size();
                     });

    PrintSectionHead("提取字符串:");
    for (std::size_t i = 0; i < ordered.size() && i < 200; ++i) {
        std::ostringstream os;
        os << std::hex << std::uppercase << std::setw(8) << std::setfill('0')
           << static_cast<std::uint64_t>(ordered[i]->offset);
        std::cout << "  @0x" << os.str() << " [" << ordered[i]->kind << "] "
                  << ordered[i]->value << '\n';
    }
    std::cout << "  ... 共 " << all.size() << " 条\n";
    return kExitSuccess;
}

int RunClasses(const Invocation& inv) {
    const auto db = OpenForContent(inv.input);
    if (db == nullptr) return kExitFailure;

    const auto classes = db->ScanObjectClasses();
    PrintSectionHead("对象类别统计:");
    if (classes.empty()) std::cout << "  (未发现)\n";
    for (std::size_t i = 0; i < classes.size() && i < 50; ++i) {
        std::cout << "  " << std::left << std::setw(40) << classes[i].class_name
                  << " x" << classes[i].count << '\n';
    }
    NoteTruncated("类别", classes.size(), 50);
    return kExitSuccess;
}

int RunPreview(const Invocation& inv) {
    const auto out_path = inv.Value("--preview");
    if (!out_path.has_value()) {
        std::cerr << "BAD_ARG missing-value --preview\n";
        return kExitUsage;
    }
    const auto db = OpenForContent(inv.input);
    if (db == nullptr) return kExitFailure;

    const auto bmp = db->TryExtractPreview();
    if (!bmp.has_value()) {
        std::cout << "未找到可导出的预览位图。\n";
        std::cerr << "PREVIEW_NONE 原件无有效内嵌预览位图，未产出 " << *out_path << '\n';
        return kExitFailure;
    }

    std::string err;
    if (!AtomicWriteBytes(*out_path, *bmp, err)) {
        std::cerr << "PREVIEW_WRITE_FAIL " << err << '\n';
        return kExitFailure;
    }
    std::cout << "预览已导出: " << *out_path << " (" << GroupDigits(bmp->size())
              << " 字节)\n";
    return kExitSuccess;
}

int RunAcis(const Invocation& inv) {
    const auto out_path = inv.Value("--acis");
    if (!out_path.has_value()) {
        std::cerr << "BAD_ARG missing-value --acis\n";
        return kExitUsage;
    }
    const auto db = OpenForContent(inv.input);
    if (db == nullptr) return kExitFailure;

    const auto payloads = db->AcisPayloads();
    std::cout << '\n' << "R2013+ ACIS 负载导出 (来自 AcDb:AcDsPrototype_1b 数据树):\n";
    if (payloads.empty()) {
        std::cout << "  无（非 AC1027+/无 AcDs 节/未含 ACIS 三族实体）\n";
        std::cerr << "ACIS_NONE 无 AcDb:AcDsPrototype_1b 负载，未产出 " << *out_path << '\n';
        return kExitFailure;
    }
    for (const auto& p : payloads) {
        std::cout << "  hdl=" << std::hex << std::uppercase << p.handle << std::dec << ' '
                  << std::left << std::setw(8) << p.type << " acis="
                  << GroupDigits(p.data.size()) << " 字节  顶点=" << p.vertices.size() << '\n';
        for (const auto& v : p.vertices)
            std::cout << "      v = (" << FmtCoord(v.x) << ", " << FmtCoord(v.y) << ", "
                      << FmtCoord(v.z) << ")\n";
    }
    const auto& first = payloads.front();
    std::string err;
    if (!AtomicWriteBytes(*out_path, first.data, err)) {
        std::cerr << "  写盘失败: " << err << '\n';
        std::cerr << "ACIS_WRITE_FAIL " << *out_path << '\n';
        return kExitFailure;
    }
    std::cout << "  → 已写 " << first.type << " hdl=" << std::hex << std::uppercase
              << first.handle << std::dec << " 的 ACIS 到 " << *out_path << '\n';
    return kExitSuccess;
}

int RunEedAudit(const Invocation& inv) {
    const auto db = OpenForContent(inv.input);
    if (db == nullptr) return kExitFailure;

    const auto t = db->EedAudit();
    for (const auto& line : t.abandon_lines) std::cout << line << '\n';
    const auto file = std::filesystem::path(inv.input).filename().string();
    std::cout << "EEDAUDIT file=" << file << " ver=" << t.version
              << " seen=" << t.objects_seen << " decoded=" << t.objects_decoded
              << " errors=" << t.object_errors << " records=" << t.records << '\n';
    std::cout << "eed sliced=" << t.sliced << " chunks=" << t.chunks
              << " unregistered=" << t.unregistered << " abandon=" << t.abandon
              << " colInfoMText=" << t.col_mtext << " colChunks=" << t.col_chunks
              << " bb01=" << t.bb01 << " bb00=" << t.bb00
              << " bbSignedTrap=" << t.bb_signed_trap << '\n';
    if (!t.col_handles.empty()) {
        std::string joined;
        const std::size_t show = std::min<std::size_t>(t.col_handles.size(), 12);
        for (std::size_t i = 0; i < show; ++i) {
            if (i > 0) joined.push_back(',');
            joined += t.col_handles[i];
        }
        if (t.col_handles.size() > 12)
            joined += "…(+" + std::to_string(t.col_handles.size() - 12) + ")";
        std::cout << "eed-col-handles " << joined << '\n';
    }
    return kExitSuccess;
}

}
