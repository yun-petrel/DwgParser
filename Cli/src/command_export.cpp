#include "commands.hpp"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "dwg/api/database.hpp"
#include "dwg/api/pdf_export.hpp"
#include "dwg/api/png_export.hpp"
#include "dwg/api/svg_export.hpp"
#include "text_encoding.hpp"

namespace dwg_cli {
namespace {

std::string EscKey(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (const char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    constexpr char kHex[] = "0123456789abcdef";
                    out += "\\u00";
                    out += kHex[(c >> 4) & 0xF];
                    out += kHex[c & 0xF];
                } else {
                    out += c;
                }
        }
    }
    return out;
}

std::unique_ptr<dwg::api::Database> OpenForExport(const std::string& path) {
    std::unique_ptr<dwg::api::Database> db;
    const auto rc = dwg::api::Database::TryOpen(path, db);

    if (rc == dwg::api::Result::kOk) return db;
    std::cerr << "LOAD_FAIL " << path << ' ' << dwg::api::ResultName(rc) << '\n';
    return nullptr;
}

void PrintRenderStats(const dwg::api::SvgRenderStats& stats) {
    std::cout << "图元=" << stats.elements << " 已投实体=" << stats.entities_drawn
              << " 未投实体=" << stats.entities_skipped << "/" << stats.entities_seen
              << " 占位实体=" << stats.placeholder_entities;

    if (stats.hatch_pattern_segments != 0)
        std::cout << " 图案段=" << stats.hatch_pattern_segments;
    std::cout << '\n';
    std::cout << "未投明细: ";
    if (stats.skipped_by_type.empty()) {
        std::cout << "无\n";
    } else {
        bool first = true;
        for (const auto& [type, count] : stats.skipped_by_type) {
            if (!first) std::cout << ' ';
            std::cout << type << '=' << count;
            first = false;
        }
        std::cout << '\n';
    }
}

std::string FormatPngCoord(double v) {
    std::ostringstream os;
    os << std::setprecision(15) << v;
    return os.str();
}

}

int RunSvg(const Invocation& inv) {
    const auto db = OpenForExport(inv.input);
    if (db == nullptr) return kExitFailure;

    const auto out_path = inv.Value("--svg");
    if (!out_path || out_path->empty()) {
        std::cerr << "BAD_ARG missing-value --svg\n";
        return kExitUsage;
    }

    dwg::api::SvgRenderStats stats;
    if (!dwg::api::WriteSvgFile(*db, *out_path, &stats, inv.Has("--dark"))) {
        std::cerr << "SVG_FAIL 写盘失败: " << *out_path << '\n';
        return kExitFailure;
    }

    std::cout << "SVG 已输出: " << *out_path << '\n';
    PrintRenderStats(stats);
    return kExitSuccess;
}

int RunPng(const Invocation& inv) {
    const auto db = OpenForExport(inv.input);
    if (db == nullptr) return kExitFailure;

    const auto out_path = inv.Value("--png");
    if (!out_path || out_path->empty()) {
        std::cerr << "BAD_ARG missing-value --png\n";
        return kExitUsage;
    }

    const auto parse_dim = [&inv](const char* flag) -> int {
        const auto v = inv.Value(flag);
        if (!v) return 0;
        try { return std::stoi(*v); } catch (...) { return 0; }
    };
    const int width = parse_dim("--png-width");
    const int height = parse_dim("--png-height");

    const bool show_lineweight =
        inv.Value("--png-lineweight").value_or(std::string("off")) != "off";
    dwg::api::SvgRenderStats stats;

    const bool has_view = inv.Has("--png-view");
    const bool has_filter = inv.Has("--png-filter");
    const bool has_space = inv.Has("--png-space");
    if (!has_view && !has_filter && !has_space) {
        if (!dwg::api::WritePngFile(*db, *out_path, width, height, &stats, inv.Has("--dark"),
                                    show_lineweight)) {
            std::cerr << "PNG_FAIL 写盘失败: " << *out_path << '\n';
            return kExitFailure;
        }
    } else {

        const int w = width > 0 ? width : 900;
        const int h = height > 0 ? height : 900;

        dwg::api::PngLayerFilter filter;
        std::string space_display;
        if (has_filter) {
            std::string err;
            if (!ParsePngFilterFile(*inv.Value("--png-filter"), filter.hidden_layers,
                                    filter.hidden_handles, err)) {

                std::cerr << "BAD_ARG --png-filter " << err << '\n';
                return kExitUsage;
            }
        }
        if (has_space) {
            const std::string mode = *inv.Value("--png-space");

            std::vector<std::uint64_t> paper_roots;
            for (const auto& b : db->BlockHeaders())
                if (b.name.rfind("*Paper_Space", 0) == 0) paper_roots.push_back(b.handle);
            const bool single_root = mode.rfind("paper:", 0) == 0;

            std::string mode_display = mode;
            if (single_root) {
                std::uint64_t handle = 0;
                std::string err;
                if (!ParsePngHexHandle(mode.substr(6), handle, err)) {
                    std::cerr << "BAD_ARG bad-value --png-space（" << err << "）\n";
                    return kExitUsage;
                }
                filter.owner_roots = {handle};
                filter.owner_mode = dwg::api::PngLayerFilter::OwnerRootMode::kInclude;
                std::ostringstream hs;
                hs << std::hex << std::uppercase << handle;
                mode_display = "paper:" + hs.str();
            } else if (mode == "model") {
                filter.owner_roots = paper_roots;
                filter.owner_mode = dwg::api::PngLayerFilter::OwnerRootMode::kExclude;
            } else {
                filter.owner_roots = paper_roots;
                filter.owner_mode = dwg::api::PngLayerFilter::OwnerRootMode::kInclude;
            }
            space_display = mode_display;
        }
        dwg::api::Bounds view;
        if (has_view) {
            double box[4] = {};
            std::string err;
            if (!ParsePngViewBox(*inv.Value("--png-view"), box, err)) {

                std::cerr << "BAD_ARG bad-value --png-view（" << err << "）\n";
                return kExitUsage;
            }
            view.valid = true;
            view.min_x = box[0];
            view.min_y = box[1];
            view.max_x = box[2];
            view.max_y = box[3];
        }

        if (has_view)
            std::cout << "PNG_VIEW: minx=" << FormatPngCoord(view.min_x)
                      << " miny=" << FormatPngCoord(view.min_y)
                      << " maxx=" << FormatPngCoord(view.max_x)
                      << " maxy=" << FormatPngCoord(view.max_y) << '\n';
        if (has_filter)
            std::cout << "PNG_FILTER: hidden_layers=" << filter.hidden_layers.size()
                      << " hidden_handles=" << filter.hidden_handles.size() << '\n';
        if (has_space) {
            std::cout << "PNG_SPACE: mode=" << space_display
                      << " roots=" << filter.owner_roots.size() << " handles=";
            if (filter.owner_roots.empty()) std::cout << '-';
            for (std::size_t i = 0; i < filter.owner_roots.size(); ++i) {
                if (i != 0) std::cout << ',';
                std::cout << std::hex << std::uppercase << filter.owner_roots[i] << std::dec;
            }
            std::cout << '\n';
        }

        int point_mode = -1;
        double point_size = std::numeric_limits<double>::quiet_NaN();
        if (inv.Has("--png-point-mode")) {
            std::string err;
            if (!ParsePngPointMode(*inv.Value("--png-point-mode"), point_mode, err)) {
                std::cerr << "BAD_ARG bad-value --png-point-mode（" << err << "）\n";
                return kExitUsage;
            }
        }
        if (inv.Has("--png-point-size")) {
            std::string err;
            if (!ParsePngPointSize(*inv.Value("--png-point-size"), point_size, err)) {
                std::cerr << "BAD_ARG bad-value --png-point-size（" << err << "）\n";
                return kExitUsage;
            }
        }
        if (inv.Has("--png-point-mode") || inv.Has("--png-point-size")) {
            std::cout << "PNG_POINT: mode=";
            if (point_mode < 0) std::cout << "auto"; else std::cout << point_mode;
            std::cout << " size=";
            if (std::isnan(point_size)) std::cout << "auto"; else std::cout << FormatPngCoord(point_size);
            std::cout << '\n';
        }

        if (!dwg::api::WritePngFileExMfc(*db, *out_path, w, h, view, &filter, &stats,
                                         inv.Has("--dark"), show_lineweight, point_mode,
                                         point_size)) {
            std::cerr << "PNG_FAIL 写盘失败: " << *out_path << '\n';
            return kExitFailure;
        }
    }

    std::error_code size_ec;
    const auto bytes =
        std::filesystem::file_size(dwg_cli::Utf8ToWide(*out_path), size_ec);
    std::cout << "PNG 已输出: " << *out_path;
    if (!size_ec) std::cout << " (" << bytes << " 字节)";
    std::cout << '\n';
    PrintRenderStats(stats);
    return kExitSuccess;
}

dwg::api::PngLayerFilter ParseLayerWhitelist(const Invocation& inv) {
    dwg::api::PngLayerFilter filter;
    if (const auto layers = inv.Value("--layers")) {
        std::string item;
        std::istringstream ls(*layers);
        while (std::getline(ls, item, ',')) {
            const auto b = item.find_first_not_of(" \t");
            if (b == std::string::npos) continue;
            const auto e = item.find_last_not_of(" \t");
            filter.layers.push_back(item.substr(b, e - b + 1));
        }
    }
    return filter;
}

std::vector<int> ParseColorWhitelist(const Invocation& inv) {
    std::vector<int> colors;
    if (const auto v = inv.Value("--colors")) {
        std::istringstream cs(*v);
        std::string item;
        while (std::getline(cs, item, ',')) {
            const auto b = item.find_first_not_of(" \t");
            if (b == std::string::npos) continue;
            const std::string word = item.substr(b, item.find_last_not_of(" \t") - b + 1);
            auto lower = word;
            for (char& c : lower)
                if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            if (lower == "bylayer") { colors.push_back(256); continue; }
            if (lower == "byblock") { colors.push_back(0); continue; }

            int aci = 0;
            try {
                aci = std::stoi(word);
            } catch (...) {
                continue;
            }
            colors.push_back(aci);
        }
    }
    return colors;
}

int RunPngLayered(const Invocation& inv) {
    const auto db = OpenForExport(inv.input);
    if (db == nullptr) return kExitFailure;

    const auto out_path = inv.Value("--pngL");
    if (!out_path || out_path->empty()) {
        std::cerr << "BAD_ARG missing-value --pngL\n";
        return kExitUsage;
    }

    dwg::api::PngLayerFilter filter = ParseLayerWhitelist(inv);
    filter.colors = ParseColorWhitelist(inv);

    const auto parse_dim = [&inv](const char* flag) -> int {
        const auto v = inv.Value(flag);
        if (!v) return 0;
        try { return std::stoi(*v); } catch (...) { return 0; }
    };
    const int width = parse_dim("--png-width");
    const int height = parse_dim("--png-height");

    dwg::api::SvgRenderStats stats;
    if (!dwg::api::WritePngLayeredFile(*db, *out_path, filter, width, height, &stats,
                                       inv.Has("--dark"))) {
        std::cerr << "PNG_FAIL 写盘失败: " << *out_path << '\n';
        return kExitFailure;
    }

    std::error_code size_ec;
    const auto bytes =
        std::filesystem::file_size(dwg_cli::Utf8ToWide(*out_path), size_ec);
    std::cout << "PNG 分层已写: " << *out_path;
    if (!size_ec) std::cout << " (" << bytes << " 字节)";
    std::cout << '\n';
    PrintRenderStats(stats);
    return kExitSuccess;
}

int RunSvgLayered(const Invocation& inv) {
    const auto db = OpenForExport(inv.input);
    if (db == nullptr) return kExitFailure;

    const auto out_path = inv.Value("--svgL");
    if (!out_path || out_path->empty()) {
        std::cerr << "BAD_ARG missing-value --svgL\n";
        return kExitUsage;
    }

    dwg::api::PngLayerFilter filter = ParseLayerWhitelist(inv);
    filter.colors = ParseColorWhitelist(inv);

    dwg::api::SvgRenderStats stats;
    if (!dwg::api::WriteSvgLayeredFile(*db, *out_path, filter, &stats, inv.Has("--dark"))) {
        std::cerr << "SVG_FAIL 写盘失败: " << *out_path << '\n';
        return kExitFailure;
    }

    std::cout << "SVG 分层已输出: " << *out_path << '\n';
    PrintRenderStats(stats);
    return kExitSuccess;
}

int RunPdf(const Invocation& inv) {
    const auto db = OpenForExport(inv.input);
    if (db == nullptr) return kExitFailure;

    const auto out_path = inv.Value("--pdf");
    if (!out_path || out_path->empty()) {
        std::cerr << "BAD_ARG missing-value --pdf\n";
        return kExitUsage;
    }

    dwg::api::SvgRenderStats stats;
    if (!dwg::api::WritePdfFile(*db, *out_path, &stats, inv.Has("--dark"))) {
        std::cerr << "PDF_FAIL 写盘失败: " << *out_path << '\n';
        return kExitFailure;
    }

    std::cout << "PDF 已输出: " << *out_path << '\n';
    PrintRenderStats(stats);
    return kExitSuccess;
}

int RunPdfLayered(const Invocation& inv) {
    const auto db = OpenForExport(inv.input);
    if (db == nullptr) return kExitFailure;

    const auto out_path = inv.Value("--pdfL");
    if (!out_path || out_path->empty()) {
        std::cerr << "BAD_ARG missing-value --pdfL\n";
        return kExitUsage;
    }

    dwg::api::PngLayerFilter filter = ParseLayerWhitelist(inv);
    filter.colors = ParseColorWhitelist(inv);

    dwg::api::SvgRenderStats stats;
    if (!dwg::api::WritePdfLayeredFile(*db, *out_path, filter, &stats, inv.Has("--dark"))) {
        std::cerr << "PDF_FAIL 写盘失败: " << *out_path << '\n';
        return kExitFailure;
    }

    std::cout << "PDF 分层已输出: " << *out_path << '\n';
    PrintRenderStats(stats);
    return kExitSuccess;
}

int RunPngLayout(const Invocation& inv) {
    const auto db = OpenForExport(inv.input);
    if (db == nullptr) return kExitFailure;

    const auto out_path = inv.Value("--png-layout");
    if (!out_path || out_path->empty()) {
        std::cerr << "BAD_ARG missing-value --png-layout\n";
        return kExitUsage;
    }
    const auto parse_dim = [&inv](const char* flag) -> int {
        const auto v = inv.Value(flag);
        if (!v) return 0;
        try { return std::stoi(*v); } catch (...) { return 0; }
    };

    dwg::api::PngLayerFilter filter = ParseLayerWhitelist(inv);
    filter.colors = ParseColorWhitelist(inv);
    const bool has_filter = !filter.layers.empty() || !filter.colors.empty();

    dwg::api::SvgRenderStats stats;
    if (!dwg::api::WritePngLayoutPageFile(*db, *out_path, parse_dim("--png-width"),
                                          parse_dim("--png-height"), &stats,
                                          inv.Has("--dark"),
                                          has_filter ? &filter : nullptr)) {
        std::cerr << "PNG_FAIL 写盘失败: " << *out_path << '\n';
        return kExitFailure;
    }

    std::error_code size_ec;
    const auto bytes =
        std::filesystem::file_size(dwg_cli::Utf8ToWide(*out_path), size_ec);
    std::cout << "PNG 已输出: " << *out_path;
    if (!size_ec) std::cout << " (" << bytes << " 字节)";
    std::cout << '\n';
    PrintRenderStats(stats);
    return kExitSuccess;
}

int RunPdfLayout(const Invocation& inv) {
    const auto db = OpenForExport(inv.input);
    if (db == nullptr) return kExitFailure;

    const auto out_path = inv.Value("--pdf-layout");
    if (!out_path || out_path->empty()) {
        std::cerr << "BAD_ARG missing-value --pdf-layout\n";
        return kExitUsage;
    }

    dwg::api::PngLayerFilter filter = ParseLayerWhitelist(inv);
    filter.colors = ParseColorWhitelist(inv);
    const bool has_filter = !filter.layers.empty() || !filter.colors.empty();

    dwg::api::SvgRenderStats stats;
    if (!dwg::api::WritePdfLayoutPageFile(*db, *out_path, &stats, inv.Has("--dark"),
                                          has_filter ? &filter : nullptr)) {
        std::cerr << "PDF_FAIL 写盘失败: " << *out_path << '\n';
        return kExitFailure;
    }

    std::cout << "PDF 已输出: " << *out_path << '\n';
    PrintRenderStats(stats);
    return kExitSuccess;
}

int RunTypes(const Invocation& inv) {
    const auto db = OpenForExport(inv.input);
    if (db == nullptr) return kExitFailure;
    std::cout << dwg::api::FormatTypeDistribution(*db);
    return kExitSuccess;
}

std::string HexCode2(std::int16_t code) {
    std::ostringstream os;
    os << std::hex << std::nouppercase << std::setw(2) << std::setfill('0')
       << static_cast<unsigned int>(static_cast<std::uint16_t>(code));
    return os.str();
}

std::string BuildTypeCountsJson(const dwg::api::Database& db) {

    std::map<std::int16_t, std::size_t> counts;
    for (const auto& f : db.Frames()) {
        if (!f.from_rescan) ++counts[f.type_code];
    }

    std::ostringstream os;
    os << "  \"typeCounts\": {\n";
    std::size_t emitted = 0;
    for (const auto& [code, count] : counts) {
        os << "    \"" << EscKey(db.ObjectTypeName(code)) << "/" << HexCode2(code) << "\": " << count
           << (++emitted < counts.size() ? "," : "") << '\n';
    }
    os << "  },\n";
    return os.str();
}

}
