#include "tolerance_render.hpp"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <string>
#include <vector>

#include "dwg/rendering/shx_text_shapes.hpp"
#include "dwg/rendering/style_shx_fonts.hpp"

namespace dwg::api {
namespace {

using dwg::rendering::FillStyle;
using dwg::rendering::ShxTextShapes;
using dwg::rendering::TextRequest;
using dwg::core::Vec2;

constexpr double kFrameHeightInTextHeights = 2.0;
constexpr double kCellPadInTextHeights = 0.35;

std::size_t FindInsensitive(const std::string& s, const std::string& needle,
                            std::size_t from) {
    if (needle.empty()) return from <= s.size() ? from : std::string::npos;
    for (std::size_t i = from; i + needle.size() <= s.size(); ++i) {
        std::size_t k = 0;
        while (k < needle.size() &&
               std::tolower(static_cast<unsigned char>(s[i + k])) ==
                   std::tolower(static_cast<unsigned char>(needle[k])))
            ++k;
        if (k == needle.size()) return i;
    }
    return std::string::npos;
}

std::vector<std::string> FcfCells(const std::string& raw) {
    std::vector<std::string> cells;
    std::size_t i = 0;
    while (i <= raw.size()) {
        const std::size_t j = FindInsensitive(raw, "%%v", i);
        const std::string part = j == std::string::npos ? raw.substr(i) : raw.substr(i, j - i);
        bool only_space = true;
        for (const char c : part)
            if (c != ' ' && c != '\t' && c != '\r' && c != '\n') only_space = false;
        if (!only_space) cells.push_back(part);
        if (j == std::string::npos) break;
        i = j + 3;
    }
    return cells;
}

std::string StripFcfSeparators(const std::string& s) {
    if (s.find("%%v") == std::string::npos && s.find("%%V") == std::string::npos) return s;
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() && s[i + 1] == '%' &&
            (s[i + 2] == 'v' || s[i + 2] == 'V')) {
            out.push_back(' ');
            i += 2;
            continue;
        }
        out.push_back(s[i]);
    }
    return out;
}

bool TryReadFontGroup(const std::string& s, std::size_t at, std::string* name,
                      std::string* chars, std::size_t* end) {
    if (at + 3 >= s.size() || s[at] != '{' || s[at + 1] != '\\' ||
        (s[at + 2] != 'F' && s[at + 2] != 'f'))
        return false;
    const std::size_t semi = s.find(';', at + 3);
    if (semi == std::string::npos) return false;
    const std::string nm = s.substr(at + 3, semi - at - 3);
    if (nm.empty() || nm.find('{') != std::string::npos ||
        nm.find('}') != std::string::npos || nm.find('\\') != std::string::npos)
        return false;
    const std::size_t close = s.find('}', semi + 1);
    if (close == std::string::npos) return false;
    const std::string body = s.substr(semi + 1, close - semi - 1);
    if (body.find('{') != std::string::npos) return false;
    if (name != nullptr) *name = nm;
    if (chars != nullptr) *chars = body;
    if (end != nullptr) *end = close + 1;
    return true;
}

bool HasSymbolGroup(const std::string& s) {
    for (std::size_t i = 0; i < s.size(); ++i)
        if (s[i] == '{' && TryReadFontGroup(s, i, nullptr, nullptr, nullptr)) return true;
    return false;
}

std::shared_ptr<const dwg::rendering::ShxFont> ResolveSymbolFont(const std::string& name) {
    if (auto f = dwg::rendering::ShxBuiltinFonts::Load(name)) return f;
    return dwg::rendering::ShxBuiltinFonts::Load(name + ".shx");
}

struct CellRun {
    int line = 0;
    double x = 0.0;
    double advance = 0.0;
    std::vector<std::vector<double>> strokes;
    std::string text;
};

void AppendText(std::vector<CellRun>* runs, int* line, double* pen, const std::string& text,
                double height, const dwg::rendering::ShxFont* main_font,
                const dwg::rendering::ShxFont* big_font) {
    std::vector<std::string> lines;
    std::size_t p = 0;
    while (p <= text.size()) {
        const std::size_t nl = text.find('\n', p);
        const std::string raw_line =
            nl == std::string::npos ? text.substr(p) : text.substr(p, nl - p);
        const std::string flat = ShxTextShapes::SanitizeText(raw_line);
        std::size_t q = 0;
        while (q <= flat.size()) {
            const std::size_t nl2 = flat.find('\n', q);
            lines.push_back(nl2 == std::string::npos ? flat.substr(q)
                                                     : flat.substr(q, nl2 - q));
            if (nl2 == std::string::npos) break;
            q = nl2 + 1;
        }
        if (nl == std::string::npos) break;
        p = nl + 1;
    }
    for (std::size_t k = 0; k < lines.size(); ++k) {
        if (!lines[k].empty()) {
            CellRun r;
            r.line = *line;
            r.x = *pen;
            const dwg::rendering::ShxTextSeg seg{lines[k], main_font, big_font, height, 1.0};
            r.advance = ShxTextShapes::Measure(seg);
            r.text = lines[k];
            *pen += r.advance;
            runs->push_back(std::move(r));
        }
        if (k + 1 < lines.size()) {
            ++*line;
            *pen = 0.0;
        }
    }
}

std::vector<CellRun> ParseCell(const std::string& raw, double height,
                               const dwg::rendering::ShxFont* main_font,
                               const dwg::rendering::ShxFont* big_font) {
    std::vector<CellRun> runs;
    if (!HasSymbolGroup(raw)) {
        CellRun r;
        r.text = ShxTextShapes::SanitizeText(raw);
        const dwg::rendering::ShxTextSeg seg{r.text, main_font, big_font, height, 1.0};
        r.advance = ShxTextShapes::Measure(seg);
        runs.push_back(std::move(r));
        return runs;
    }

    int line = 0;
    double pen = 0;
    std::size_t i = 0;
    while (i < raw.size()) {
        std::string name, chars;
        std::size_t end = 0;
        bool font_hit = TryReadFontGroup(raw, i, &name, &chars, &end);
        std::shared_ptr<const dwg::rendering::ShxFont> font =
            font_hit ? ResolveSymbolFont(name) : nullptr;
        if (font_hit && font != nullptr) {
            const dwg::rendering::ShxTextSeg seg{chars, font.get(), nullptr, height, 1.0};
            CellRun r;
            r.line = line;
            r.x = pen;
            for (const auto& stroke : ShxTextShapes::Strokes(seg)) {
                const std::size_t n = stroke.size() / 2;
                if (n < 2) continue;
                r.strokes.push_back(stroke);
            }
            if (!r.strokes.empty()) {
                r.advance = ShxTextShapes::Measure(seg);
                pen += r.advance;
                runs.push_back(std::move(r));
                i = end;
                continue;
            }

        }

        std::size_t j = i;
        while (j < raw.size()) {
            std::string nm2, ch2;
            std::size_t e2 = 0;
            if (TryReadFontGroup(raw, j, &nm2, &ch2, &e2) &&
                ResolveSymbolFont(nm2) != nullptr)
                break;
            ++j;
        }
        AppendText(&runs, &line, &pen, raw.substr(i, j - i), height, main_font, big_font);
        i = j;
    }
    return runs;
}

}

bool RenderToleranceFcf(const EntityInfo& e, dwg::rendering::DrawDevice& dev,
                        const dwg::rendering::StrokeStyle& stroke) {
    if (e.text.empty()) return false;

    const Vec2 anchor{e.center.x, e.center.y};

    double rot = 0.0;
    if (std::fabs(e.tol_dir_x) > 1e-12 || std::fabs(e.tol_dir_y) > 1e-12)
        rot = std::atan2(e.tol_dir_y, e.tol_dir_x);

    const double height = e.dim_text_height > 0.0
                              ? e.dim_text_height
                              : (e.height > 0.0 ? e.height : 2.5);

    auto [fcf_main_font, fcf_big_font] =
        dwg::rendering::StyleShxFonts::Pair(e.style_font_file, e.style_bigfont_file);
    const auto* main_font = fcf_main_font.get();
    const auto* big_font = fcf_big_font.get();

    const auto cells = FcfCells(e.text);
    if (cells.empty()) {
        TextRequest req;
        req.text = StripFcfSeparators(e.text);
        req.anchor = Vec2{anchor.x, anchor.y};
        req.height = height;
        req.rotation = rot;
        req.color = stroke.color;
        req.main_font = fcf_main_font;
        req.big_font = fcf_big_font;
        dev.DrawText(req);
        return true;
    }

    const double cos_r = std::cos(rot), sin_r = std::sin(rot);
    const auto pt = [&](double x, double y) {
        return Vec2{static_cast<float>(anchor.x + x * cos_r - y * sin_r),
                    static_cast<float>(anchor.y + x * sin_r + y * cos_r)};
    };

    const double pad = e.dim_gap > 0.0 ? e.dim_gap : kCellPadInTextHeights * height;
    const double pitch = ShxTextShapes::LinePitch(height, 1.0);
    std::vector<double> widths(cells.size(), 0.0);
    std::vector<std::vector<CellRun>> runs(cells.size());
    int max_lines = 1;
    for (std::size_t i = 0; i < cells.size(); ++i) {
        runs[i] = ParseCell(cells[i], height, main_font, big_font);
        double w = 0.0;
        for (const auto& r : runs[i]) w = std::max(w, r.x + r.advance);
        widths[i] = w + 2.0 * pad;
        int n = 1;
        for (const char c : cells[i])
            if (c == '\n') ++n;
        max_lines = std::max(max_lines, n);
    }

    double total_w = 0.0;
    for (const double w : widths) total_w += w;
    const double box_h =
        kFrameHeightInTextHeights * height + static_cast<double>(max_lines - 1) * pitch;
    const double half_h = box_h / 2.0;

    const auto emit_rect = [&](double x0, double y0, double x1, double y1) {
        const Vec2 a = pt(x0, y0), b = pt(x1, y0), c = pt(x1, y1), d = pt(x0, y1);
        const std::vector<Vec2> poly{a, b, c, d};
        dev.DrawPolyline(poly, false, stroke, FillStyle::NoFill());
    };
    emit_rect(0.0, half_h, total_w, -half_h);
    double edge = 0.0;
    for (std::size_t i = 0; i + 1 < cells.size(); ++i) {
        edge += widths[i];
        emit_rect(edge, half_h, edge, -half_h);
    }

    const double baseline = -height / 2.0;
    double left = 0.0;
    for (std::size_t i = 0; i < cells.size(); ++i) {
        for (const auto& r : runs[i]) {
            const double base_y = baseline - static_cast<double>(r.line) * pitch;
            for (const auto& s : r.strokes) {
                std::vector<Vec2> poly;
                poly.reserve(s.size() / 2);
                for (std::size_t k = 0; k + 1 < s.size(); k += 2)
                    poly.push_back(pt(left + pad + s[k], base_y + s[k + 1]));
                dev.DrawPolyline(poly, false, stroke, FillStyle::NoFill());
            }
            if (!r.text.empty()) {
                TextRequest req;
                req.text = r.text;
                req.anchor = pt(left + pad + r.x, base_y);
                req.height = height;
                req.rotation = rot;
                req.color = stroke.color;
                req.main_font = fcf_main_font;
                req.big_font = fcf_big_font;
                dev.DrawText(req);
            }
        }
        left += widths[i];
    }
    return true;
}

}
