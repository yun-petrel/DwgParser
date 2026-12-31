#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include "svg_export_internal.hpp"
#include "dwg/api/dimension_plan.hpp"
#include "dwg/core/objects/nurbs_sampler.hpp"
#include "dwg/core/model/entities/spline.hpp"
#include "dwg/core/model/entities/hatch_geometry.hpp"
#include "mleader_render.hpp"
#include "tolerance_render.hpp"
#include "dwg/rendering/aci_palette.hpp"
#include "dwg/rendering/style_shx_fonts.hpp"
#include "dwg/rendering/style_ttf_fonts.hpp"

namespace dwg::api::svg_internal {
namespace {

constexpr double kLeaderDotSmallRadiusRatio = 1.0 / 8.0;

void DrawGridLineWithGaps(DrawDevice& dev, const TableBasis& basis, const Vec2& a,
                          const Vec2& b, std::vector<std::pair<double, double>> covers,
                          const Stroke& stroke) {
    for (auto& c : covers)
        if (c.first > c.second) std::swap(c.first, c.second); std::sort(covers.begin(), covers.end());
    const bool horizontal = std::abs(a.y - b.y) < std::abs(a.x - b.x);
    const double lo = horizontal ? std::min(a.x, b.x) : std::min(a.y, b.y);
    const double hi = horizontal ? std::max(a.x, b.x) : std::max(a.y, b.y);
    const auto pt = [&](const double t) {
        const Vec2 local = horizontal ? Vec2{t, a.y} : Vec2{a.x, t};
        return basis.Apply(local.x, -local.y);
    };
    double pos = lo;
    for (const auto& [c0, c1] : covers) {
        if (c1 <= pos) continue;
        if (c0 >= hi) break;
        if (c0 > pos) dev.DrawLine(pt(pos), pt(std::min(c0, hi)), stroke);
        pos = std::max(pos, c1);
        if (pos >= hi) break;
    }
    if (pos < hi) dev.DrawLine(pt(pos), pt(hi), stroke);
}

struct ArcSegment {
    Vec2 center;
    double radius = 0.0;
    double start_angle = 0.0;
    double sweep = 0.0;
};

bool MakeArcSegment(const Vec2& a, const Vec2& b, double bulge, ArcSegment& out) {
    if (!std::isfinite(bulge) || std::fabs(bulge) <= 1e-12) return false;
    const double theta = 4.0 * std::atan(bulge);
    if (!std::isfinite(theta) || std::fabs(theta) >= 2.0 * 3.14159265358979323846) return false;
    const double dx = b.x - a.x, dy = b.y - a.y;
    const double d = std::hypot(dx, dy);
    if (!(d > 1e-12) || !std::isfinite(d)) return false;
    const double half = theta * 0.5;
    const double sin_half = std::sin(half);
    if (std::fabs(sin_half) <= 1e-15) return false;
    const double radius = d / (2.0 * sin_half);
    const double nx = -dy / d, ny = dx / d;
    const double offset = d / (2.0 * std::tan(half));
    out.center = Vec2{(a.x + b.x) * 0.5 + nx * offset, (a.y + b.y) * 0.5 + ny * offset};
    out.radius = std::fabs(radius);
    out.start_angle = std::atan2(a.y - out.center.y, a.x - out.center.x);
    out.sweep = theta;
    return out.radius > 1e-12 && std::isfinite(out.radius);
}

void FillWideArc(DrawDevice& dev, const ArcSegment& arc, double h0, double h1,
                 const Fill& fill) {
    const double sweep_abs = std::fabs(arc.sweep);
    int steps = static_cast<int>(std::ceil(sweep_abs / (3.14159265358979323846 / 64.0)));
    steps = std::max(8, std::min(256, steps));
    std::vector<Vec2> outer, inner;
    outer.reserve(static_cast<std::size_t>(steps) + 1u);
    inner.reserve(static_cast<std::size_t>(steps) + 1u);
    for (int k = 0; k <= steps; ++k) {
        const double t = static_cast<double>(k) / steps;
        const double ang = arc.start_angle + arc.sweep * t;
        const double ux = std::cos(ang), uy = std::sin(ang);
        const double h = h0 + (h1 - h0) * t;
        const double bx = arc.center.x + arc.radius * ux;
        const double by = arc.center.y + arc.radius * uy;
        outer.push_back(Vec2{bx + ux * h, by + uy * h});
        inner.push_back(Vec2{bx - ux * h, by - uy * h});
    }
    std::vector<Vec2> ring;
    ring.reserve(outer.size() * 2);
    const auto append = [&ring](const Vec2& p) {
        if (!ring.empty()) {
            const Vec2& q = ring.back();
            if (std::fabs(p.x - q.x) <= 1e-12 && std::fabs(p.y - q.y) <= 1e-12) return;
        }
        ring.push_back(p);
    };
    for (const Vec2& p : outer) append(p);
    for (auto it = inner.rbegin(); it != inner.rend(); ++it) append(*it);
    if (ring.size() >= 3) {
        if (std::fabs(ring.front().x - ring.back().x) <= 1e-12 &&
            std::fabs(ring.front().y - ring.back().y) <= 1e-12)
            ring.pop_back();
    }
    if (ring.size() >= 3) dev.FillPolygon(ring, fill);
}

bool DrawWideLwPolyline(DrawDevice& dev, const EntityInfo& e, const std::vector<Vec2>& pts,
                        const Stroke& stroke) {
    const std::size_t n = pts.size();
    if (n < 2) return false;
    std::vector<double> sw(n, 0.0), ew(n, 0.0), bulges(n, 0.0);
    if (e.vertex_start_widths.size() == n && e.vertex_end_widths.size() == n) {
        for (std::size_t i = 0; i < n; ++i) {
            sw[i] = (std::isfinite(e.vertex_start_widths[i]) && e.vertex_start_widths[i] > 0.0)
                        ? e.vertex_start_widths[i]
                        : 0.0;
            ew[i] = (std::isfinite(e.vertex_end_widths[i]) && e.vertex_end_widths[i] > 0.0)
                        ? e.vertex_end_widths[i]
                        : 0.0;
        }
    } else if (std::isfinite(e.constant_width) && e.constant_width > 0.0) {
        std::fill(sw.begin(), sw.end(), e.constant_width);
        std::fill(ew.begin(), ew.end(), e.constant_width);
    } else {
        return false;
    }
    if (e.bulges.size() == n) {
        for (std::size_t i = 0; i < n; ++i)
            bulges[i] = std::isfinite(e.bulges[i]) ? e.bulges[i] : 0.0;
    }
    bool any_width = false;
    for (std::size_t i = 0; i < n; ++i) {
        if (sw[i] > 0.0 || ew[i] > 0.0) {
            any_width = true;
            break;
        }
    }
    if (!any_width) return false;

    const Fill fill = Fill::Solid(stroke.color, false, 1.0);
    const std::size_t segs = e.closed ? n : n - 1;
    for (std::size_t i = 0; i < segs; ++i) {
        const std::size_t j = (i + 1) % n;
        const Vec2 a = pts[i], b = pts[j];
        const double h0 = sw[i] * 0.5, h1 = ew[i] * 0.5;
        ArcSegment arc;
        if (MakeArcSegment(a, b, bulges[i], arc)) {
            if (!(h0 > 0.0) && !(h1 > 0.0)) {
                if (arc.sweep > 0.0)
                    dev.DrawArc(arc.center, arc.radius, arc.start_angle,
                                arc.start_angle + arc.sweep, stroke);
                else
                    dev.DrawArc(arc.center, arc.radius, arc.start_angle + arc.sweep,
                                arc.start_angle, stroke);
            } else {
                FillWideArc(dev, arc, h0, h1, fill);
            }
            continue;
        }
        const double dx = b.x - a.x, dy = b.y - a.y;
        const double len = std::hypot(dx, dy);
        if (!(len > 1e-12) || !std::isfinite(len)) continue;
        const double nx = -dy / len, ny = dx / len;
        if (!(h0 > 0.0) && !(h1 > 0.0)) {
            dev.DrawLine(a, b, stroke);
            continue;
        }
        std::vector<Vec2> ring;
        ring.reserve(4);
        if (h0 <= 0.0 && h1 > 0.0) {
            ring = {a, Vec2{b.x + nx * h1, b.y + ny * h1}, Vec2{b.x - nx * h1, b.y - ny * h1}};
        } else if (h0 > 0.0 && h1 <= 0.0) {
            ring = {Vec2{a.x + nx * h0, a.y + ny * h0}, b, Vec2{a.x - nx * h0, a.y - ny * h0}};
        } else {
            ring = {Vec2{a.x + nx * h0, a.y + ny * h0}, Vec2{b.x + nx * h1, b.y + ny * h1},
                    Vec2{b.x - nx * h1, b.y - ny * h1}, Vec2{a.x - nx * h0, a.y - ny * h0}};
        }
        dev.FillPolygon(ring, fill);
    }

    const std::size_t first = e.closed ? 0 : 1;
    const std::size_t last = e.closed ? n : n - 1;
    for (std::size_t i = first; i < last; ++i) {
        const double h = std::max(ew[(i + n - 1) % n], sw[i]) * 0.5;
        if (!(h > 0.0) || !std::isfinite(h)) continue;
        constexpr int kSides = 16;
        std::vector<Vec2> circle;
        circle.reserve(kSides);
        for (int k = 0; k < kSides; ++k) {
            const double ang = 2.0 * 3.14159265358979323846 * k / kSides;
            circle.push_back(Vec2{pts[i].x + std::cos(ang) * h, pts[i].y + std::sin(ang) * h});
        }
        dev.FillPolygon(circle, fill);
    }
    return true;
}

}

double MarkerRadiusWorld(double scale) noexcept {
    if (!(scale > 0.0)) return kMarkerDiameterOut * 0.5 / kScale;
    return kMarkerDiameterOut * 0.5 / scale;
}

double PointMarkerRadiusWorld(double pdsize, double viewport_height_world) noexcept {
    if (!std::isfinite(pdsize)) return 0.0;
    if (pdsize > 0.0) return pdsize * 0.5;
    const double percent = pdsize == 0.0 ? 5.0 : -pdsize;
    if (!std::isfinite(viewport_height_world) || !(viewport_height_world > 0.0)) return 0.0;
    return percent / 400.0 * viewport_height_world;
}

Stroke DimensionPartStroke(std::int32_t aci, const Stroke& base, bool dark) {
    Stroke s = base;
    if (aci > 0) {
        s.by_layer = false;
        s.color = dwg::rendering::AdaptInkForBackground(
            dwg::rendering::AciRgb(static_cast<std::uint16_t>(aci)), dark);
    }
    return s;
}

bool SampleFitSplinePoints(const EntityInfo& e, std::vector<Vec2>* out) {
    if (out == nullptr || e.type != "Spline" || e.spline_nurbs) return false;
    if (e.vertices.size() < 3 || e.vertices.size() > 256) return false;
    std::vector<dwg::core::Vec3> fit;
    fit.reserve(e.vertices.size());
    for (const auto& v : e.vertices) {
        if (!std::isfinite(v.x) || !std::isfinite(v.y)) return false;
        fit.push_back(dwg::core::Vec3{v.x, v.y, v.z});
    }
    const auto tangent3 = [](const Point& t) {
        return dwg::core::Vec3{std::isfinite(t.x) ? t.x : 0.0,
                               std::isfinite(t.y) ? t.y : 0.0,
                               std::isfinite(t.z) ? t.z : 0.0};
    };
    std::vector<dwg::core::Vec3> ctrl3;
    std::vector<double> knots;
    if (!dwg::core::FitSplineCubicCurve(fit, tangent3(e.spline_begin_tangent),
                                        tangent3(e.spline_end_tangent), &ctrl3, &knots))
        return false;
    constexpr int kDegree = 3;
    if (!dwg::core::NurbsCanEvaluate(kDegree, ctrl3.size(), knots.size())) return false;
    std::vector<dwg::core::Vec2> ctrl;
    ctrl.reserve(ctrl3.size());
    for (const auto& c : ctrl3) ctrl.push_back(dwg::core::Vec2{c.x, c.y});
    const std::vector<dwg::core::Vec2> sampled =
        dwg::core::NurbsSample(ctrl, knots, kDegree, {}, false);
    if (sampled.size() < 2) return false;
    for (const auto& p : sampled)
        if (!std::isfinite(p.x) || !std::isfinite(p.y)) return false;
    out->clear();
    out->reserve(sampled.size());
    for (const auto& p : sampled) out->push_back(Vec2{p.x, p.y});
    return true;
}

bool Project(const EntityInfo& e, SvgShape shape, DrawDevice& dev, Stroke stroke,
             double marker_radius, bool dark, int pdmode, bool sized_point_marker) {
    const std::uint32_t ink = InkOf(e, dark);
    if (ink != 0) {
        stroke.by_layer = false;
        stroke.color = ink;
    }

    stroke.width_px = dwg::api::StrokeWidthPxOf(e);

    stroke.dash_pattern = dwg::api::DashPatternOf(e);
    switch (shape) {
        case SvgShape::kLine: {
            const Vec2 a = ToVec2(e.start), b = ToVec2(e.end);

            if (a == b) return false;
            dev.DrawLine(a, b, stroke);
            return true;
        }
        case SvgShape::kCircle:
            dev.DrawCircle(ToVec2(e.center), e.radius, stroke, Fill::NoFill());
            return true;
        case SvgShape::kArc:
            dev.DrawArc(ToVec2(e.center), e.radius, e.start_angle, e.end_angle, stroke);
            return true;
        case SvgShape::kPoint: {

            Fill fill;
            fill.none = false;
            fill.color = ink;
            const auto marker = dwg::rendering::PointMarkerFromPdmode(pdmode);
            if (!sized_point_marker && marker == dwg::rendering::PointMarker::kDot) {
                dev.DrawCircle(ToVec2(e.center), marker_radius, stroke, fill);
                return true;
            }

            const double device_radius = sized_point_marker ? marker_radius : 0.0;
            dev.DrawPointMarker(ToVec2(e.center), stroke, fill, device_radius);
            return true;
        }
        case SvgShape::kShape: {
            const auto strokes = ShapeStrokesOf(e);
            if (strokes.empty()) return false;
            Stroke shape_stroke;
            shape_stroke.color = ink;
            const Fill no_fill;
            for (const auto& stroke_points : strokes)
                dev.DrawPolyline(stroke_points, false, shape_stroke, no_fill);
            return true;
        }
        case SvgShape::kPolyline: {

            if (e.type == "Mesh") {
                bool drew = false;
                const std::size_t pairs = e.vertices.size() / 2;
                for (std::size_t i = 0; i < pairs; ++i) {
                    const Vec2 a = ToVec2(e.vertices[2 * i]);
                    const Vec2 b = ToVec2(e.vertices[2 * i + 1]);
                    if (a == b) continue;
                    dev.DrawLine(a, b, stroke);
                    drew = true;
                }
                return drew;
            }

            if (e.type == "Spline" && !e.spline_nurbs) {
                std::vector<Vec2> fit_pts;
                if (SampleFitSplinePoints(e, &fit_pts)) {
                    dev.DrawPolyline(fit_pts, false, stroke, Fill::NoFill());
                    return true;
                }
            }

            if (e.type == "Spline" && e.spline_nurbs
                && dwg::core::NurbsCanEvaluate(e.spline_degree, e.vertices.size(),
                                               e.spline_knots.size())) {
                std::vector<dwg::core::Vec2> ctrl;
                ctrl.reserve(e.vertices.size());
                for (const auto& v : e.vertices) ctrl.push_back(dwg::core::Vec2{v.x, v.y});
                const auto sampled = dwg::core::NurbsSample(ctrl, e.spline_knots,
                                                            e.spline_degree, e.spline_weights,
                                                            e.spline_rational);
                if (sampled.size() >= 2) {
                    std::vector<Vec2> pts;
                    pts.reserve(sampled.size());
                    for (const auto& p : sampled) pts.push_back(Vec2{p.x, p.y});
                    dev.DrawPolyline(pts, false, stroke, Fill::NoFill());
                    return true;
                }
            }
            if (e.vertices.size() < 2) return false;
            std::vector<Vec2> pts;
            pts.reserve(e.vertices.size());
            for (const auto& v : e.vertices) pts.push_back(ToVec2(v));

            if ((e.type == "LwPolyline" || e.type == "Polyline2D") &&
                DrawWideLwPolyline(dev, e, pts, stroke))
                return true;

            if (e.type == "Leader" && e.leader_arrowhead_on && e.vertices.size() >= 2) {
                const double len = (e.dim_style_resolved && e.dim_asz > 0.0)
                                       ? e.dim_asz
                                       : kDimArrowLen;
                if (len > 0.0 && std::isfinite(len)) {
                    const Vec2 tip = pts[0];
                    double vx = pts[1].x - pts[0].x, vy = pts[1].y - pts[0].y;
                    const double n = std::sqrt(vx * vx + vy * vy);
                    if (n >= 1e-12) {
                        if (e.leader_arrowhead_type == 8) {
                            dev.DrawCircle(tip, len * kLeaderDotSmallRadiusRatio, stroke,
                                           Fill::Solid(ink, false, 1.0));
                        } else {
                            vx /= n;
                            vy /= n;
                            const double w = len * kDimArrowWidthRatio;
                            const Vec2 base_mid{pts[0].x + vx * len, pts[0].y + vy * len};
                            const double px = -vy * w / 2.0, py = vx * w / 2.0;
                            const Vec2 ring[3] = {
                                tip, Vec2{base_mid.x + px, base_mid.y + py},
                                Vec2{base_mid.x - px, base_mid.y - py}};
                            dev.FillPolygon(ring, Fill::Solid(ink, false, 1.0));
                        }
                    }
                }
            }
            dev.DrawPolyline(pts, e.closed, stroke, Fill::NoFill());
            return true;
        }
        case SvgShape::kPolygon: {
            if (e.vertices.size() < 3) return false;

            const bool solid_family = (e.type == "Solid" || e.type == "Trace");
            std::vector<Vec2> pts;
            pts.reserve(std::min<std::size_t>(e.vertices.size(), 4));
            for (std::size_t i = 0; i < e.vertices.size() && i < 4; ++i)
                pts.push_back(ToVec2(e.vertices[i]));
            if (pts.size() < 3) return false;

            if (e.type == "3dFace") {
                const unsigned invis = static_cast<unsigned>(e.face_invis_flags) & 0x0Fu;
                if (invis == 0u) {
                    dev.DrawPolyline(pts, true, stroke, Fill::NoFill());
                    return true;
                }
                const std::size_t n = pts.size();
                for (std::size_t i = 0; i < n; ++i) {
                    if ((invis & (1u << i)) != 0u) continue;
                    const Vec2& a = pts[i];
                    const Vec2& b = pts[(i + 1) % n];
                    if (a == b) continue;
                    dev.DrawLine(a, b, stroke);
                }
                return true;
            }
            if (solid_family) {
                bool arrow = false;
                if (e.vertices.size() >= 4) {
                    for (std::size_t i = 0; i < pts.size() && !arrow; ++i)
                        for (std::size_t j = i + 1; j < pts.size(); ++j) {
                            const double dx = pts[i].x - pts[j].x, dy = pts[i].y - pts[j].y;
                            if (dx * dx + dy * dy <= 1e-12) { arrow = true; break; }
                        }
                }

                if (pts.size() == 4 && !arrow) {
                    const double e01x = pts[1].x - pts[0].x, e01y = pts[1].y - pts[0].y;
                    const double e12x = pts[2].x - pts[1].x, e12y = pts[2].y - pts[1].y;
                    const double e23x = pts[3].x - pts[2].x, e23y = pts[3].y - pts[2].y;
                    const double c1 = e01x * e12y - e01y * e12x;
                    const double c2 = e12x * e23y - e12y * e23x;
                    const bool self_crossing =
                        (c1 > 1e-12 && c2 < -1e-12) || (c1 < -1e-12 && c2 > 1e-12);
                    if (self_crossing) std::swap(pts[2], pts[3]);
                }
                if (arrow)
                    dev.FillPolygon(pts, Fill::Solid(ink, false, 1.0));
                else
                    dev.FillPolygon(pts, Fill::Solid(ink, true, 1.0));
                return true;
            }
            dev.FillPolygon(pts, Fill::Solid(ink, true, 1.0));
            return true;
        }
        case SvgShape::kHatch: {

            bool drew = false;
            if (e.solid_fill) {

                std::vector<std::vector<Vec2>> rings;
                rings.reserve(e.hatch_rings.size());
                for (const auto& ring : e.hatch_rings) {
                    if (ring.size() < 3) continue;
                    std::vector<Vec2> v;
                    v.reserve(ring.size());
                    for (const auto& v0 : ring) v.push_back(ToVec2(v0));
                    rings.push_back(std::move(v));
                }
                const auto groups = dwg::core::HatchFillGroups(rings, e.hatch_style);
                Fill fill;
                fill.none = false;
                fill.stroked = false;
                fill.color = ink;

                if (e.hatch_gradient && e.hatch_gradient_stops.size() == 2) {
                    fill = Fill::LinearGradient(
                        dwg::rendering::GradientStop{e.hatch_gradient_stops[0].first,
                                                     e.hatch_gradient_stops[0].second},
                        dwg::rendering::GradientStop{e.hatch_gradient_stops[1].first,
                                                     e.hatch_gradient_stops[1].second},
                        e.hatch_gradient_angle);
                }
                for (const auto& group : groups) {
                    std::vector<std::vector<Vec2>> domain;
                    domain.reserve(group.size());
                    for (const std::size_t idx : group) domain.push_back(rings[idx]);
                    if (domain.size() == 1)
                        dev.FillPolygon(domain.front(), fill);
                    else
                        dev.FillPolygonWithHoles(domain, fill);
                    drew = true;
                }
            }
            if (!e.hatch_pattern_segments.empty()) {

                std::vector<dwg::rendering::PathSeg> segs;
                segs.reserve(e.hatch_pattern_segments.size() * 2);
                for (const auto& [a, b] : e.hatch_pattern_segments) {
                    dwg::rendering::PathSeg move;
                    move.kind = dwg::rendering::PathSeg::Kind::kMove;
                    move.point = ToVec2(a);
                    segs.push_back(move);
                    dwg::rendering::PathSeg line;
                    line.kind = dwg::rendering::PathSeg::Kind::kLine;
                    line.point = ToVec2(b);
                    segs.push_back(line);
                }
                dev.DrawPath(segs, false, stroke, Fill::NoFill());
                drew = true;
            }
            return drew;
        }
        case SvgShape::kText: {

            dwg::rendering::TextRequest req = MakeTextRequest(e);

            req.color = ink;
            dev.DrawText(req);
            return true;
        }
        case SvgShape::kRect: {
            const double hw = e.width * 0.5;
            const double hh = e.height * 0.5;
            dev.DrawRect(Vec2{e.center.x - hw, e.center.y - hh},
                         Vec2{e.center.x + hw, e.center.y + hh}, stroke);
            return true;
        }
        case SvgShape::kTable: {
            const auto [w, h] = TableSize(e);
            const auto basis = TableBasisOf(e);
            if (basis.rotated) {
                const std::array<Vec2, 4> corners{
                    basis.Apply(0.0, 0.0), basis.Apply(w, 0.0),
                    basis.Apply(w, h), basis.Apply(0.0, h)};
                dev.DrawPolyline(corners, true, stroke, Fill::NoFill());
            } else {
                dev.DrawRect(basis.Apply(0.0, h), basis.Apply(w, 0.0), stroke);
            }
            const std::size_t cols = e.table_col_widths.size();
            const std::size_t rows = e.table_row_heights.size();
            std::vector<double> xs{0.0};
            for (const double c : e.table_col_widths) xs.push_back(xs.back() + c);
            std::vector<double> ys{0.0};
            for (const double r : e.table_row_heights) ys.push_back(ys.back() - r);
            const auto spans = TableMergedSpans(e);
            for (std::size_t j = 1; j < cols; ++j) {
                std::vector<std::pair<double, double>> covers;
                for (const auto& s : spans)
                    if (s.left < j && s.right >= j)
                        covers.push_back({ys[s.bottom + 1], ys[s.top]});
                DrawGridLineWithGaps(dev, basis, Vec2{xs[j], -h}, Vec2{xs[j], 0.0},
                                     std::move(covers), stroke);
            }
            for (std::size_t i = 1; i < rows; ++i) {
                std::vector<std::pair<double, double>> covers;
                for (const auto& s : spans)
                    if (s.top < i && s.bottom >= i)
                        covers.push_back({xs[s.left], xs[s.right + 1]});
                DrawGridLineWithGaps(dev, basis, Vec2{0.0, ys[i]}, Vec2{w, ys[i]},
                                     std::move(covers), stroke);
            }
            for (const auto& ct : TableCellTexts(e)) {
                dwg::rendering::TextRequest req = ct.req;
                req.color = ink;
                dev.DrawText(req);
            }
            return true;
        }
        case SvgShape::kInsertMarker:

            dev.DrawCircle(ToVec2(e.center), marker_radius, stroke, Fill::NoFill());
            return true;
        case SvgShape::kDimension: {
            bool drew = false;

            const auto plan = PlanDimension(e);
            if (plan) {

                const auto part_stroke = [&](std::int32_t aci) {
                    return DimensionPartStroke(aci, stroke, dark);
                };
                for (const auto& seg : plan->lines)
                    dev.DrawLine(ToVec2(seg.a), ToVec2(seg.b),
                                 part_stroke(seg.extension ? e.dimclre : e.dimclrd));
                const Fill arrow_fill{part_stroke(e.dimclrd).color, false, false};
                for (const auto& ar : plan->arrows) {
                    const auto ring = DimensionArrowRing(ar, plan->arrow_length);
                    const std::array<Vec2, 3> pts{ToVec2(ring[0]), ToVec2(ring[1]),
                                                  ToVec2(ring[2])};
                    dev.FillPolygon(pts, arrow_fill);
                }
                drew = !plan->lines.empty() || !plan->arrows.empty();
            } else if (e.vertices.size() >= 2) {

                std::vector<Vec2> pts;
                pts.reserve(e.vertices.size());
                for (const auto& v : e.vertices) pts.push_back(ToVec2(v));
                dev.DrawPolyline(pts, false, stroke, Fill::NoFill());
                drew = true;
            }
            const std::string dim_text = DimensionRenderText(e);
            if (!dim_text.empty()) {
                dwg::rendering::TextRequest req;
                req.text = dim_text;

                req.anchor = plan ? ToVec2(plan->text_pos) : ToVec2(e.center);

                if (e.dim_block_handle != 0) {
                    req.horizontal_align = e.text_h_align;
                    req.vertical_align = e.text_v_align;
                } else if (plan) {
                    req.horizontal_align = 1;
                    req.vertical_align = 2;
                }

                req.height = e.dim_text_height > 0.0 ? e.dim_text_height : 1.0;

                req.rotation = plan ? plan->text_rotation : e.rotation;
                req.color = ink;

                auto [dim_main_font, dim_big_font] =
                    dwg::rendering::StyleShxFonts::Pair(e.style_font_file,
                                                        e.style_bigfont_file);
                req.main_font = std::move(dim_main_font);
                req.big_font = std::move(dim_big_font);

                auto dim_ttf = dwg::rendering::StyleTtfFonts::Resolve(e.style_font_file);
                req.ttf_font = std::move(dim_ttf.primary);
                req.ttf_cjk_font = std::move(dim_ttf.cjk);
                req.stroke_width_px = dwg::api::StrokeWidthPxOf(e);
                dev.DrawText(req);
                drew = true;
            }
            return drew;
        }
        case SvgShape::kTolerance:

            return RenderToleranceFcf(e, dev, stroke);
        case SvgShape::kEllipse: {

            const Vec2 c{e.center.x, e.center.y};
            const Vec2 a{e.start.x, e.start.y};
            constexpr double kTwoPi = 6.28318530717958647692;
            const double ratio =
                (e.axis_ratio > 0.0 && std::isfinite(e.axis_ratio)) ? e.axis_ratio : 1.0;
            const Vec2 b{-a.y * ratio, a.x * ratio};
            const double t0 = e.start_angle;
            double t1 = e.end_angle;
            if (!(t1 > t0) || !std::isfinite(t0) || !std::isfinite(t1))
                t1 = t0 + kTwoPi;
            const double span = std::min(t1 - t0, kTwoPi * 2.0);
            const bool closed = span >= kTwoPi - 1e-6;
            const int steps = std::max(24, std::min(256,
                                  static_cast<int>(std::ceil(span / 0.1))));
            std::vector<Vec2> pts;
            pts.reserve(static_cast<std::size_t>(steps) + 1);
            for (int i = 0; i <= steps; ++i) {
                const double t = t0 + span * static_cast<double>(i) / steps;
                const double ct = std::cos(t), st = std::sin(t);
                pts.push_back(Vec2{c.x + a.x * ct + b.x * st,
                                   c.y + a.y * ct + b.y * st});
            }
            dev.DrawPolyline(pts, closed, stroke, Fill::NoFill());
            return true;
        }
        case SvgShape::kMLeader:

            return detail::ProjectMLeader(e, dev, stroke, ink);
        case SvgShape::kSkip:
            return false;
    }
    return false;
}

}
