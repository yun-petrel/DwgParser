#include "svg_projection_helpers.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>

#include "dwg/api/database.hpp"
#include "dwg/api/svg_export.hpp"
#include "dwg/core/model/geometry.hpp"
#include "dwg/rendering/aci_palette.hpp"
#include "dwg/rendering/shx_font.hpp"
#include "dwg/rendering/shx_text_shapes.hpp"
#include "dwg/rendering/style_shx_fonts.hpp"
#include "dwg/rendering/style_ttf_fonts.hpp"
#include "dwg/rendering/text_backend.hpp"
#include "dwg/rendering/text_ink_box.hpp"

namespace dwg::api {

std::uint32_t InkOf(const EntityInfo& e, bool dark) noexcept {
    return dwg::api::InkRgbOf(e, dark);
}

std::pair<double, double> TableSize(const EntityInfo& e) noexcept {
    double w = 0.0, h = 0.0;
    for (const double c : e.table_col_widths) w += c;
    for (const double r : e.table_row_heights) h += r;
    if (w <= 0.0) w = e.table_columns > 0 ? static_cast<double>(e.table_columns) : 1.0;
    if (h <= 0.0) h = e.table_rows > 0 ? static_cast<double>(e.table_rows) : 1.0;
    return {w, h};
}

TableBasis TableBasisOf(const EntityInfo& e) noexcept {
    TableBasis basis;
    basis.origin = {e.center.x, e.center.y};
    const double x = e.table_horiz_direction.x;
    const double y = e.table_horiz_direction.y;
    const double length = std::hypot(x, y);
    if (!std::isfinite(length) || length <= 1e-12) return basis;
    basis.right = {x / length, y / length};
    basis.down = {basis.right.y, -basis.right.x};
    basis.angle = std::atan2(basis.right.y, basis.right.x);
    basis.rotated = std::fabs(basis.angle) > 1e-12;
    return basis;
}

const Point& TextAnchorOf(const EntityInfo& e) noexcept {

    return (e.horiz_mode != 0 || e.vert_mode != 0) ? e.alignment_point : e.center;
}

dwg::rendering::TextRequest MakeTextRequest(const EntityInfo& e) {
    dwg::rendering::TextRequest req;
    req.text = e.text;
    const auto& anchor = TextAnchorOf(e);
    req.anchor = dwg::core::Vec2{anchor.x, anchor.y};
    req.height = e.height > 0.0 ? e.height : 1.0;
    req.rotation = e.rotation;

    const bool is_mtext = e.type == "MText";
    const double style_wf = e.style_width_factor > 0.0 ? e.style_width_factor : 1.0;
    const double entity_wf = e.text_width_factor > 0.0 ? e.text_width_factor : 1.0;
    req.width_factor = is_mtext ? style_wf : entity_wf;
    const double style_obl =
        std::isfinite(e.style_oblique_angle) ? e.style_oblique_angle : 0.0;
    const double entity_obl = std::isfinite(e.oblique_angle) ? e.oblique_angle : 0.0;
    req.oblique_angle = is_mtext ? style_obl : entity_obl;

    req.mirrored_x = !is_mtext && (e.text_generation_flags & 2) != 0;
    req.mirrored_y = !is_mtext && (e.text_generation_flags & 4) != 0;
    req.horizontal_align = e.text_h_align;
    req.vertical_align = e.text_v_align;

    req.generation_flags = is_mtext ? 0 : e.text_generation_flags;
    req.line_gap = e.text_line_gap > 0 ? e.text_line_gap : 1.0;
    req.rect_width = e.width;

    req.stroke_width_px = dwg::api::StrokeWidthPxOf(e);

    const char* force_ttf_env = std::getenv("DWG_TTF_FORCE");
    const bool force_ttf = force_ttf_env != nullptr && *force_ttf_env != '\0';
    if (!force_ttf) {

        auto [main_font, big_font] =
            dwg::rendering::StyleShxFonts::Pair(e.style_font_file, e.style_bigfont_file);
        req.main_font = std::move(main_font);
        req.big_font = std::move(big_font);

        auto ttf = dwg::rendering::StyleTtfFonts::Resolve(e.style_font_file);
        req.ttf_font = std::move(ttf.primary);
        req.ttf_cjk_font = std::move(ttf.cjk);
    }
    return req;
}

namespace {

double CellTextWidth(const dwg::rendering::TextRequest& req) {
    const std::string flat = dwg::rendering::ShxTextShapes::SanitizeText(req.text);
    double max_w = 0.0;
    std::string line;
    const auto flush = [&] {
        if (line.empty()) return;
        dwg::rendering::ShxTextSeg seg;
        seg.text = line;
        seg.main_font = req.main_font.get();
        seg.big_font = req.big_font.get();
        seg.cap_px = req.height;
        seg.wf = req.width_factor > 0.0 ? req.width_factor : 1.0;
        max_w = std::max(max_w, dwg::rendering::ShxTextShapes::Measure(seg));
        line.clear();
    };
    for (const char ch : flat) {
        if (ch == '\n') {
            flush();
        } else {
            line.push_back(ch);
        }
    }
    flush();
    return max_w;
}

}

std::vector<TableMergedSpan> TableMergedSpans(const EntityInfo& e) {
    std::vector<TableMergedSpan> spans;
    const std::size_t cols = e.table_col_widths.size();
    const std::size_t rows = e.table_row_heights.size();
    if (cols == 0 || rows == 0) return spans;

    for (const auto& mg : e.table_merged_cells) {
        if (mg.top < 0 || mg.left < 0 || mg.top > mg.bottom || mg.left > mg.right ||
            mg.bottom >= static_cast<std::int32_t>(rows) ||
            mg.right >= static_cast<std::int32_t>(cols))
            continue;
        spans.push_back({static_cast<std::size_t>(mg.top), static_cast<std::size_t>(mg.left),
                         static_cast<std::size_t>(mg.bottom), static_cast<std::size_t>(mg.right)});
    }
    if (!spans.empty()) return spans;

    for (std::size_t i = 0; i < e.table_cells.size() && i < rows * cols; ++i) {
        const auto mw = static_cast<std::size_t>(std::max(e.table_cells[i].merged_width, 1));
        const auto mh = static_cast<std::size_t>(std::max(e.table_cells[i].merged_height, 1));
        if (mw <= 1 && mh <= 1) continue;
        const std::size_t r = i / cols, c = i % cols;
        spans.push_back({r, c, std::min(rows - 1, r + mh - 1), std::min(cols - 1, c + mw - 1)});
    }
    return spans;
}

std::vector<TableCellText> TableCellTexts(const EntityInfo& e) {
    std::vector<TableCellText> out;
    const std::size_t cols = e.table_col_widths.size();
    const std::size_t rows = e.table_row_heights.size();
    if (cols == 0 || rows == 0 || e.table_cells.empty()) return out;
    const auto basis = TableBasisOf(e);
    std::vector<double> xs{0.0};
    for (const double c : e.table_col_widths) xs.push_back(xs.back() + c);
    std::vector<double> ys{0.0};
    for (const double r : e.table_row_heights) ys.push_back(ys.back() - r);
    const auto spans = TableMergedSpans(e);
    const auto covered = [&](std::size_t r, std::size_t c) {
        for (const auto& s : spans)
            if (r >= s.top && r <= s.bottom && c >= s.left && c <= s.right &&
                !(r == s.top && c == s.left))
                return true;
        return false;
    };
    constexpr double kCellPad = 0.2;
    for (std::size_t i = 0; i < e.table_cells.size() && i < rows * cols; ++i) {
        const auto& cell = e.table_cells[i];
        const std::size_t r = i / cols, c = i % cols;
        if (cell.is_merged_value || covered(r, c)) continue;

        const std::string shown =
            !cell.formatted_value.empty() ? cell.formatted_value : cell.text;
        if (shown.empty()) continue;
        auto mw = static_cast<std::size_t>(std::max(cell.merged_width, 1));
        auto mh = static_cast<std::size_t>(std::max(cell.merged_height, 1));
        for (const auto& s : spans) {
            if (s.top == r && s.left == c) {
                mw = s.right - s.left + 1;
                mh = s.bottom - s.top + 1;
                break;
            }
        }
        TableCellText ct;
        ct.left = xs[c];
        ct.right = xs[std::min(cols, c + mw)];
        ct.top = ys[r];
        ct.bottom = ys[std::min(rows, r + mh)];
        const double avail = (ct.right - ct.left) - 2.0 * kCellPad;
        if (avail <= 0.0) continue;

        int a = 5;
        if (cell.has_alignment && cell.alignment >= 1 && cell.alignment <= 9)
            a = cell.alignment;
        const int col = (a - 1) % 3;
        const int row = (a - 1) / 3;
        dwg::rendering::TextRequest req;
        req.text = shown;

        const double anchor_x = col == 0   ? ct.left + kCellPad
                                : col == 1 ? (ct.left + ct.right) / 2.0
                                           : ct.right - kCellPad;
        const double anchor_y = row == 0   ? ct.top - kCellPad
                                : row == 1 ? (ct.top + ct.bottom) / 2.0
                                           : ct.bottom + kCellPad;
        req.anchor = dwg::core::Vec2{anchor_x, anchor_y};

        req.height = (cell.has_text_height && cell.text_height > 0.0)
                         ? cell.text_height
                         : e.table_row_heights[r] * 0.5;
        if (req.height <= 0.0) continue;
        req.rotation = 0.0;
        req.horizontal_align = static_cast<std::uint8_t>(col);
        req.vertical_align = static_cast<std::uint8_t>(3 - row);

        req.rect_width = avail;

        if (const char* force_ttf_env = std::getenv("DWG_TTF_FORCE");
            force_ttf_env == nullptr || *force_ttf_env == '\0') {
            auto [cell_main, cell_big] =
                dwg::rendering::StyleShxFonts::Pair(e.style_font_file, e.style_bigfont_file);
            req.main_font = std::move(cell_main);
            req.big_font = std::move(cell_big);

            std::string cell_font = e.style_font_file;
            if (cell_font.empty()) cell_font = "arial.ttf";
            auto cell_ttf = dwg::rendering::StyleTtfFonts::Resolve(cell_font);
            req.ttf_font = std::move(cell_ttf.primary);
            req.ttf_cjk_font = std::move(cell_ttf.cjk);
        }
        const double measured = CellTextWidth(req);
        if (measured > avail && measured > 0.0) req.height *= avail / measured;

        bool keep = true;
        for (int iter = 0; iter < 3 && keep; ++iter) {
            auto ink = dwg::rendering::TextInkBoxWorld(req);
            if (!ink.IsValid()) break;
            const double avail_h = (ct.top - ct.bottom) - 2.0 * kCellPad;
            const double ink_w = ink.MaxX() - ink.MinX();
            const double ink_h = ink.MaxY() - ink.MinY();
            double ratio = 1.0;
            if (ink_w > avail && ink_w > 0.0) ratio = std::min(ratio, avail / ink_w);
            if (ink_h > avail_h && ink_h > 0.0) ratio = std::min(ratio, avail_h / ink_h);
            if (ratio < 1.0) {
                if (req.height * ratio <= 0.0) {
                    keep = false;
                    break;
                }
                req.height *= ratio;
            }
            ink = dwg::rendering::TextInkBoxWorld(req);
            if (!ink.IsValid()) break;
            double dx = 0.0, dy = 0.0;
            if (ink.MaxX() > ct.right - kCellPad) dx = ct.right - kCellPad - ink.MaxX();
            if (ink.MinX() < ct.left + kCellPad) dx = ct.left + kCellPad - ink.MinX();
            if (ink.MaxY() > ct.top - kCellPad) dy = ct.top - kCellPad - ink.MaxY();
            if (ink.MinY() < ct.bottom + kCellPad) dy = ct.bottom + kCellPad - ink.MinY();
            req.anchor.x += dx;
            req.anchor.y += dy;
        }
        if (keep) {
            const auto ink = dwg::rendering::TextInkBoxWorld(req);
            keep = ink.IsValid() && ink.MaxX() <= ct.right - kCellPad + 1e-9 &&
                   ink.MinX() >= ct.left + kCellPad - 1e-9 &&
                   ink.MinY() >= ct.bottom + kCellPad - 1e-9 &&
                   ink.MaxY() <= ct.top - kCellPad + 1e-9;
        }
        if (!keep) continue;
        const std::array<dwg::core::Vec2, 4> corners{
            basis.Apply(ct.left, -ct.top), basis.Apply(ct.right, -ct.top),
            basis.Apply(ct.right, -ct.bottom), basis.Apply(ct.left, -ct.bottom)};
        ct.left = std::min({corners[0].x, corners[1].x, corners[2].x, corners[3].x});
        ct.right = std::max({corners[0].x, corners[1].x, corners[2].x, corners[3].x});
        ct.top = std::max({corners[0].y, corners[1].y, corners[2].y, corners[3].y});
        ct.bottom = std::min({corners[0].y, corners[1].y, corners[2].y, corners[3].y});
        req.anchor = basis.Apply(req.anchor.x, -req.anchor.y);
        req.rotation = basis.angle;
        ct.req = std::move(req);
        out.push_back(std::move(ct));
    }
    return out;
}

double Percentile(const std::vector<double>& sorted, double p) {
    const double idx = p * static_cast<double>(sorted.size() - 1);
    const auto lo = static_cast<std::size_t>(idx);
    const std::size_t hi = std::min(lo + 1, sorted.size() - 1);
    const double t = idx - static_cast<double>(lo);
    return sorted[lo] + (sorted[hi] - sorted[lo]) * t;
}

dwg::core::Box3 RobustFrameBox(const FramePoints& pts, const dwg::core::Box3& full) {

    (void)pts;
    return full;
}

}
