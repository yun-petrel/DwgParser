#include "mleader_render.hpp"

#include <cmath>

#include "dwg/api/dimension_plan.hpp"
#include "dwg/rendering/draw_device.hpp"
#include "dwg/rendering/shx_font.hpp"
#include "dwg/rendering/shx_text_shapes.hpp"
#include "dwg/rendering/style_ttf_fonts.hpp"

namespace dwg::api::detail {

using dwg::rendering::DrawDevice;

namespace {

using dwg::core::Vec2;
using dwg::rendering::FillStyle;
using dwg::rendering::PathSeg;
using dwg::rendering::StrokeStyle;
using dwg::rendering::TextRequest;

bool Finite(double v) noexcept { return std::isfinite(v); }

bool ArrowFits(double size, double tip_x, double tip_y, double anchor_x, double anchor_y) noexcept {
    if (!Finite(size) || size <= 0.0) return false;
    const double dx = anchor_x - tip_x;
    const double dy = anchor_y - tip_y;
    return size * size <= dx * dx + dy * dy;
}

bool AppendPolyline(DrawDevice& dev, const StrokeStyle& stroke, std::uint32_t rgba,
                    const std::vector<Point>& pts, double arrow_size) {
    if (pts.size() < 2) return false;
    std::vector<Vec2> w;
    w.reserve(pts.size());
    for (const auto& p : pts) w.push_back(Vec2{p.x, p.y});
    std::vector<PathSeg> segs;
    segs.reserve(pts.size());
    PathSeg move;
    move.kind = PathSeg::Kind::kMove;
    move.point = w.front();
    segs.push_back(move);
    for (std::size_t i = 1; i < w.size(); ++i) {
        PathSeg line;
        line.kind = PathSeg::Kind::kLine;
        line.point = w[i];
        segs.push_back(line);
    }
    dev.DrawPath(segs, false, stroke, FillStyle::NoFill());

    if (ArrowFits(arrow_size, pts[0].x, pts[0].y, pts[1].x, pts[1].y))
        DrawArrow(dev, rgba, pts[0].x, pts[0].y, pts[1].x, pts[1].y, arrow_size);
    return true;
}

void AppendDogleg(DrawDevice& dev, const StrokeStyle& stroke, const Point& from,
                  const Point& dir, double len) {
    if (!Finite(len) || len <= 0.0) return;
    double dx = dir.x, dy = dir.y;
    const double n = std::sqrt(dx * dx + dy * dy);
    if (n < 1e-9) {
        dx = 1.0;
        dy = 0.0;
    } else {
        dx /= n;
        dy /= n;
    }
    dev.DrawLine(Vec2{from.x, from.y}, Vec2{from.x + dx * len, from.y + dy * len}, stroke);
}

}

void DrawArrow(DrawDevice& dev, std::uint32_t rgba, double tip_x, double tip_y,
               double nx_x, double nx_y, double size) {
    if (!Finite(size) || size <= 0.0) return;
    const double vx = tip_x - nx_x, vy = tip_y - nx_y;
    const double n = std::sqrt(vx * vx + vy * vy);
    if (n < 1e-9) return;

    const double w = size * kDimArrowWidthRatio * 0.5;
    const double bx = tip_x - vx / n * size, by = tip_y - vy / n * size;
    const double px = -vy / n * w, py = vx / n * w;
    const std::array<Vec2, 3> tri{Vec2{tip_x, tip_y}, Vec2{bx + px, by + py},
                                  Vec2{bx - px, by - py}};
    FillStyle fill;
    fill.none = false;
    fill.stroked = false;
    fill.color = rgba;
    dev.FillPolygon(tri, fill);
}

bool ProjectMLeader(const EntityInfo& e, DrawDevice& dev, const StrokeStyle& stroke,
                    std::uint32_t rgba) {
    bool any_line = false;
    for (const auto& node : e.mleader_nodes) {
        const Point* leader_end = nullptr;
        for (const auto& line : node.lines) {
            const double arrow = line.arrow_size;
            if (AppendPolyline(dev, stroke, rgba, line.points, arrow)) {
                any_line = true;
                leader_end = &line.points.back();
            } else if (line.points.size() == 1) {
                leader_end = nullptr;

                const Point& p0 = line.points[0];
                double nx = p0.x - node.dogleg_vector.x, ny = p0.y - node.dogleg_vector.y;
                if (node.has_landing) {
                    nx = node.dogleg_from.x;
                    ny = node.dogleg_from.y;
                    dev.DrawLine(Vec2{p0.x, p0.y}, Vec2{nx, ny}, stroke);
                    if (!ArrowFits(arrow, p0.x, p0.y, nx, ny)) {

                        DrawArrow(dev, rgba, p0.x, p0.y, nx, ny, 0.0);
                    } else {
                        DrawArrow(dev, rgba, p0.x, p0.y, nx, ny, arrow);
                    }
                } else {
                    DrawArrow(dev, rgba, p0.x, p0.y, nx, ny, arrow);
                }
                any_line = true;
            }
        }

        if (node.has_landing && node.has_dogleg) {
            const double len = Finite(node.dogleg_length) && node.dogleg_length > 0.0
                                   ? node.dogleg_length
                                   : e.mleader_dogleg_length;
            if (Finite(len) && len > 1e-9) {
                if (leader_end != nullptr &&
                    (leader_end->x != node.dogleg_from.x ||
                     leader_end->y != node.dogleg_from.y)) {
                    dev.DrawLine(Vec2{leader_end->x, leader_end->y},
                                 Vec2{node.dogleg_from.x, node.dogleg_from.y}, stroke);
                }
                AppendDogleg(dev, stroke, node.dogleg_from, node.dogleg_vector, len);
            }
        }
    }

    if (!any_line && e.mleader_flat_points.size() >= 2) {
        std::vector<Point> flat = e.mleader_flat_points;
        AppendPolyline(dev, stroke, rgba, flat, 0.0);
        any_line = true;
    }

    const std::string text = dwg::rendering::ShxTextShapes::SanitizeText(e.text);
    bool blank = true;
    for (const char ch : text) {
        if (ch != ' ' && ch != '\n' && ch != '\r' && ch != '\t') {
            blank = false;
            break;
        }
    }
    if (!blank && Finite(e.mleader_text_height) && e.mleader_text_height > 0.0) {
        TextRequest req;

        req.text = e.text;

        const double top_shift =
            (dwg::rendering::ShxTextShapes::kEmFactor - 1.0) * e.mleader_text_height;
        const double cs = std::cos(e.mleader_content_rotation);
        const double sn = std::sin(e.mleader_content_rotation);
        req.anchor = Vec2{e.mleader_content_pos.x - sn * top_shift,
                          e.mleader_content_pos.y + cs * top_shift};
        req.height = e.mleader_text_height;
        if (Finite(e.mleader_mtext_line_spacing_factor) &&
            e.mleader_mtext_line_spacing_factor > 0.0) {

            req.line_gap = e.mleader_mtext_line_spacing_factor /
                           dwg::rendering::ShxTextShapes::kViewerAtLeastK;
        }
        req.rotation = e.mleader_content_rotation;

        if (e.mleader_mtext_alignment == 2) req.horizontal_align = 1;
        else if (e.mleader_mtext_alignment == 3) req.horizontal_align = 2;
        else req.horizontal_align = 0;
        req.vertical_align = 3;

        req.align_horizontal_to_ink = true;
        req.color = rgba;

        const std::string& content_font = e.mleader_content_font_file;
        if (dwg::rendering::StyleTtfFonts::IsTtfName(content_font)) {
            auto ttf = dwg::rendering::StyleTtfFonts::Resolve(content_font);
            req.ttf_font = std::move(ttf.primary);
            req.ttf_cjk_font = std::move(ttf.cjk);

            req.font_family = dwg::rendering::StyleTtfFonts::DisplayFamily(content_font);
        } else {
            if (!content_font.empty())
                req.main_font = dwg::rendering::ShxBuiltinFonts::Load(content_font);
            if (!e.mleader_content_bigfont_file.empty())
                req.big_font =
                    dwg::rendering::ShxBuiltinFonts::Load(e.mleader_content_bigfont_file);
        }
        dev.DrawText(req);
        any_line = true;
    }
    return any_line;
}

}
