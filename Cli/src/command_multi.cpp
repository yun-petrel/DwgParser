#include "commands.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

#include "dwg/core/io/atomic_write.hpp"

#include "args.hpp"
#include "dwg/api/database.hpp"
#include "dwg/api/pdf_export.hpp"
#include "dwg/api/png_export.hpp"
#include "dwg/api/svg_export.hpp"
#include "text_encoding.hpp"

namespace dwg_cli {
namespace {

std::unique_ptr<dwg::api::Database> OpenForMulti(const std::string& path) {
    std::unique_ptr<dwg::api::Database> db;
    const auto rc = dwg::api::Database::TryOpen(path, db);

    if (rc == dwg::api::Result::kOk) return db;
    std::cerr << "LOAD_FAIL " << path << ' ' << dwg::api::ResultName(rc) << '\n';
    return nullptr;
}

int ParseDim(const Invocation& inv, const char* flag) {
    const auto v = inv.Value(flag);
    if (!v) return 0;
    try { return std::stoi(*v); } catch (...) { return 0; }
}

dwg::api::PngLayerFilter ParseLayerWhitelist(const Invocation& inv) {
    dwg::api::PngLayerFilter filter;
    if (const auto layers = inv.Value("--layers")) {
        std::istringstream ls(*layers);
        std::string item;
        while (std::getline(ls, item, ',')) {
            const auto b = item.find_first_not_of(" \t");
            if (b == std::string::npos) continue;
            const auto e = item.find_last_not_of(" \t");
            filter.layers.push_back(item.substr(b, e - b + 1));
        }
    }
    return filter;
}

bool AtomicWriteBytesUtf8(const std::string& path, const std::vector<std::uint8_t>& bytes,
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

int RunQueryMulti(const Invocation& inv) {
    const auto db = OpenForMulti(inv.input);
    if (db == nullptr) return kExitFailure;

    const bool dark = inv.Has("--dark");
    const int width = ParseDim(inv, "--png-width");
    const int height = ParseDim(inv, "--png-height");
    dwg::api::PngLayerFilter filter = ParseLayerWhitelist(inv);
    filter.colors = ParseColorWhitelist(inv);
    const bool has_filter = !filter.layers.empty() || !filter.colors.empty();
    const dwg::api::PngLayerFilter* filter_ptr = has_filter ? &filter : nullptr;

    int rc = kExitSuccess;

    const auto fail = [&rc](const char* tag, const std::string& path) {
        std::cerr << tag << " " << path << '\n';
        rc = kExitFailure;
    };

    PrintEntitiesOf(*db);

    if (const auto p = inv.Value("--acis"); p.has_value() && !p->empty()) {
        const auto payloads = db->AcisPayloads();
        std::cout << "\nR2013+ ACIS 负载导出 (来自 AcDb:AcDsPrototype_1b 数据树):\n";
        if (payloads.empty()) {
            std::cout << "  无（非 AC1027+/无 AcDs 节/未含 ACIS 三族实体）\n";
            fail("ACIS_NONE", *p);
        } else {
            for (const auto& a : payloads) {
                std::cout << "  hdl=" << std::hex << std::uppercase << a.handle << std::dec
                          << ' ' << std::left << std::setw(8) << a.type << " acis="
                          << a.data.size() << " 字节  顶点=" << a.vertices.size() << '\n';
            }
            std::string err;
            if (AtomicWriteBytesUtf8(*p, payloads.front().data, err))
                std::cout << "ACIS 已输出: " << *p << '\n';
            else
                fail("ACIS_WRITE_FAIL", *p + " (" + err + ")");
        }
    }

    if (const auto p = inv.Value("--json"); p.has_value() && !p->empty()) {
        if (WriteJsonFile(*db, *p))
            std::cout << "JSON 已输出: " << *p << '\n';
        else
            fail("JSON_FAIL", *p);
    }

    dwg::api::SvgRenderStats stats;
    if (const auto p = inv.Value("--svg"); p.has_value() && !p->empty()) {
        if (dwg::api::WriteSvgFile(*db, *p, &stats, dark))
            std::cout << "SVG 已输出: " << *p << '\n';
        else
            fail("SVG_FAIL", *p);
    }
    if (const auto p = inv.Value("--png"); p.has_value() && !p->empty()) {
        const bool show_lineweight =
            inv.Value("--png-lineweight").value_or(std::string("off")) != "off";
        if (dwg::api::WritePngFile(*db, *p, width, height, &stats, dark, show_lineweight))
            std::cout << "PNG 已输出: " << *p << '\n';
        else
            fail("PNG_FAIL", *p);
    }
    if (const auto p = inv.Value("--pngL"); p.has_value() && !p->empty()) {
        if (dwg::api::WritePngLayeredFile(*db, *p, filter, width, height, &stats, dark))
            std::cout << "PNG(分层) 已输出: " << *p << '\n';
        else
            fail("PNG_FAIL", *p);
    }
    if (const auto p = inv.Value("--svgL"); p.has_value() && !p->empty()) {
        if (dwg::api::WriteSvgLayeredFile(*db, *p, filter, &stats, dark))
            std::cout << "SVG(分层) 已输出: " << *p << '\n';
        else
            fail("SVG_FAIL", *p);
    }
    if (const auto p = inv.Value("--pdf"); p.has_value() && !p->empty()) {
        if (dwg::api::WritePdfFile(*db, *p, &stats, dark))
            std::cout << "PDF 已输出: " << *p << '\n';
        else
            fail("PDF_FAIL", *p);
    }
    if (const auto p = inv.Value("--pdfL"); p.has_value() && !p->empty()) {
        if (dwg::api::WritePdfLayeredFile(*db, *p, filter, &stats, dark))
            std::cout << "PDF(分层) 已输出: " << *p << '\n';
        else
            fail("PDF_FAIL", *p);
    }
    if (const auto p = inv.Value("--png-layout"); p.has_value() && !p->empty()) {
        if (dwg::api::WritePngLayoutPageFile(*db, *p, width, height, &stats, dark, filter_ptr))
            std::cout << "PNG 已输出: " << *p << '\n';
        else
            fail("PNG_FAIL", *p);
    }
    if (const auto p = inv.Value("--pdf-layout"); p.has_value() && !p->empty()) {
        if (dwg::api::WritePdfLayoutPageFile(*db, *p, &stats, dark, filter_ptr))
            std::cout << "PDF 已输出: " << *p << '\n';
        else
            fail("PDF_FAIL", *p);
    }

    if (const auto p = inv.Value("--preview"); p.has_value() && !p->empty()) {
        const auto bmp = db->TryExtractPreview();
        if (!bmp.has_value()) {
            std::cout << "未找到可导出的预览位图。\n";
            fail("PREVIEW_NONE", *p);
        } else {
            std::string err;
            if (AtomicWriteBytesUtf8(*p, *bmp, err))
                std::cout << "预览已导出: " << *p << " (" << bmp->size() << " 字节)\n";
            else
                fail("PREVIEW_WRITE_FAIL", *p + " (" + err + ")");
        }
    }

    return rc;
}

}
