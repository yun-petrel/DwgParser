#include "dwg/api/svg_export.hpp"
#include "dwg/api/block_expand.hpp"
#include "dwg/api/dimension_plan.hpp"
#include "dwg/api/png_export.hpp"
#include "dwg/api/pdf_export.hpp"
#include "mleader_render.hpp"
#include "tolerance_render.hpp"
#include "dim_block_text.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dwg/core/model/geometry.hpp"
#include "dwg/core/model/entities/hatch_geometry.hpp"
#include "dwg/core/objects/nurbs_sampler.hpp"
#include "dwg/rendering/aci_palette.hpp"
#include "dwg/rendering/device_base.hpp"
#include "dwg/rendering/device_factory.hpp"
#include "dwg/rendering/draw_device.hpp"
#include "dwg/rendering/pdf_device.hpp"
#include "dwg/rendering/png_encoder.hpp"
#include "dwg/rendering/raster_device.hpp"
#include "dwg/rendering/shx_font.hpp"
#include "dwg/rendering/shx_shape.hpp"
#include "dwg/rendering/style_shx_fonts.hpp"
#include "dwg/rendering/svg_device.hpp"
#include "dwg/rendering/shx_font.hpp"
#include "dwg/rendering/text_ink_box.hpp"
#include "svg_projection_helpers.hpp"
#include "svg_export_internal.hpp"

namespace dwg::api {
namespace svg_internal {

constexpr std::uint32_t kBlueInk = 0x0000FFu;

void AddFrame(Box3& box, FramePoints* pts, const dwg::core::Vec3& p) {
    box.Add(p); if (pts != nullptr) pts->Add(p);
}

void AddFrame(Box3& box, FramePoints* pts, const dwg::core::Vec2& p) {
    box.Add(p);
    if (pts != nullptr) pts->Add(dwg::core::Vec3{p.x, p.y, 0.0});
}
constexpr double kPi = 3.14159265358979323846;

void AddArcTight(Box3& box, FramePoints* pts, const EntityInfo& e) {
    const auto at = [&e](double ang) {
        return dwg::core::Vec3{e.center.x + e.radius * std::cos(ang),
                               e.center.y + e.radius * std::sin(ang), 0.0};
    };
    AddFrame(box, pts, at(e.start_angle));
    AddFrame(box, pts, at(e.end_angle));
    double sweep = e.end_angle - e.start_angle;
    while (sweep < 0.0) sweep += 2.0 * kPi;
    while (sweep >= 2.0 * kPi) sweep -= 2.0 * kPi;
    for (int q = 0; q < 4; ++q) {
        const double ang = q * (kPi * 0.5);
        double delta = ang - e.start_angle;
        while (delta < 0.0) delta += 2.0 * kPi;
        if (delta <= sweep) AddFrame(box, pts, at(ang));
    }
}

void AddEllipseArcTight(Box3& box, FramePoints* pts, const EntityInfo& e) {
    const double ax = e.start.x, ay = e.start.y;
    const double ratio =
        (e.axis_ratio > 0.0 && std::isfinite(e.axis_ratio)) ? e.axis_ratio : 1.0;
    const double bx = -ay * ratio, by = ax * ratio;
    const double rx = std::hypot(ax, bx), ry = std::hypot(ay, by);
    if (!(rx > 0.0) || !std::isfinite(rx) || !std::isfinite(ry)) {
        AddFrame(box, pts, ToVec2(e.center));
        return;
    }
    constexpr double kTwoPi = 6.28318530717958647692;
    double t0 = e.start_angle, t1 = e.end_angle;
    if (!std::isfinite(t0) || !std::isfinite(t1) || !(t1 > t0)) t1 = t0 + kTwoPi;
    const double span = std::min(t1 - t0, kTwoPi * 2.0);
    if (!std::isfinite(span) || span < 0.0) {
        AddFrame(box, pts, ToVec2(e.center));
        return;
    }
    if (span >= kTwoPi - 1e-6) {
        AddFrame(box, pts,
                 dwg::core::Vec3{e.center.x - rx, e.center.y - ry, 0.0});
        AddFrame(box, pts,
                 dwg::core::Vec3{e.center.x + rx, e.center.y + ry, 0.0});
        return;
    }
    const auto at = [&](double t) {
        const double ct = std::cos(t), st = std::sin(t);
        return dwg::core::Vec3{e.center.x + ax * ct + bx * st,
                               e.center.y + ay * ct + by * st, 0.0};
    };
    AddFrame(box, pts, at(t0));
    AddFrame(box, pts, at(t0 + span));
    const auto add_extrema = [&](double alpha, double amp) {
        if (!(amp > 0.0)) return;

        const double k0 = std::ceil((t0 - alpha) / kPi - 1e-12);
        const double k1 = std::floor((t0 + span - alpha) / kPi + 1e-12);
        for (double k = k0; k <= k1 && k - k0 < 4.0; k += 1.0)
            AddFrame(box, pts, at(alpha + k * kPi));
    };
    add_extrema(std::atan2(bx, ax), rx);
    add_extrema(std::atan2(by, ay), ry);
}

std::vector<std::vector<dwg::core::Vec2>> ShapeStrokesOf(const EntityInfo& e) {
    std::vector<std::vector<dwg::core::Vec2>> out;
    if (e.style_font_file.empty() || e.shape_id <= 0) return out;
    const auto font = dwg::rendering::ShxBuiltinFonts::Load(e.style_font_file);
    if (font == nullptr) return out;
    out = dwg::rendering::ShxShapeShapes::Strokes(*font, e.shape_id, e.height, e.rotation,
                                                  e.text_width_factor, e.oblique_angle);
    const double ox = e.center.x, oy = e.center.y;
    for (auto& stroke : out)
        for (auto& p : stroke) {
            p.x += ox;
            p.y += oy;
        }
    return out;
}

void AccumulateWidePolylineExtent(const EntityInfo& e, Box3& box, FramePoints* pts) {
    const std::size_t n = e.vertices.size();
    if (n < 2) return;
    std::vector<double> sw(n, 0.0), ew(n, 0.0), bulges(n, 0.0);
    if (e.vertex_start_widths.size() == n && e.vertex_end_widths.size() == n) {
        for (std::size_t i = 0; i < n; ++i) {
            sw[i] = (std::isfinite(e.vertex_start_widths[i]) && e.vertex_start_widths[i] > 0.0)
                        ? e.vertex_start_widths[i] : 0.0;
            ew[i] = (std::isfinite(e.vertex_end_widths[i]) && e.vertex_end_widths[i] > 0.0)
                        ? e.vertex_end_widths[i] : 0.0;
        }
    } else if (std::isfinite(e.constant_width) && e.constant_width > 0.0) {
        std::fill(sw.begin(), sw.end(), e.constant_width);
        std::fill(ew.begin(), ew.end(), e.constant_width);
    } else {
        return;
    }
    if (e.bulges.size() == n)
        for (std::size_t i = 0; i < n; ++i)
            bulges[i] = std::isfinite(e.bulges[i]) ? e.bulges[i] : 0.0;
    bool any_width = false;
    for (std::size_t i = 0; i < n; ++i)
        if (sw[i] > 0.0 || ew[i] > 0.0) { any_width = true; break; }
    if (!any_width) return;
    const auto add = [&box, pts](double x, double y) {
        AddFrame(box, pts, dwg::core::Vec3{x, y, 0.0});
    };
    const auto vx = [&e](std::size_t i) { return ToVec2(e.vertices[i]); };
    const std::size_t segs = e.closed ? n : n - 1;
    for (std::size_t i = 0; i < segs; ++i) {
        const std::size_t j = (i + 1) % n;
        const Vec2 a = vx(i), b = vx(j);
        const double h0 = sw[i] * 0.5, h1 = ew[i] * 0.5;
        if (!(h0 > 0.0) && !(h1 > 0.0)) continue;

        if (std::isfinite(bulges[i]) && std::fabs(bulges[i]) > 1e-12) {
            const double theta = 4.0 * std::atan(bulges[i]);
            const double dx = b.x - a.x, dy = b.y - a.y;
            const double d = std::hypot(dx, dy);
            const double sin_half = std::sin(theta * 0.5);
            if (std::isfinite(theta) && std::fabs(theta) < 2.0 * kPi && d > 1e-12 &&
                std::fabs(sin_half) > 1e-15) {
                const double nx = -dy / d, ny = dx / d;
                const double offset = d / (2.0 * std::tan(theta * 0.5));
                const double cx = (a.x + b.x) * 0.5 + nx * offset;
                const double cy = (a.y + b.y) * 0.5 + ny * offset;
                const double r = std::fabs(d / (2.0 * sin_half));
                if (r > 1e-12 && std::isfinite(r)) {
                    const double a0 = std::atan2(a.y - cy, a.x - cx);
                    int steps = static_cast<int>(std::ceil(std::fabs(theta) / (kPi / 64.0)));
                    steps = std::max(8, std::min(256, steps));
                    for (int k = 0; k <= steps; ++k) {
                        const double t = static_cast<double>(k) / steps;
                        const double ang = a0 + theta * t;
                        const double ux = std::cos(ang), uy = std::sin(ang);
                        const double h = h0 + (h1 - h0) * t;
                        const double bx = cx + r * ux, by = cy + r * uy;
                        add(bx + ux * h, by + uy * h);
                        add(bx - ux * h, by - uy * h);
                    }
                    continue;
                }
            }
        }

        const double dx = b.x - a.x, dy = b.y - a.y;
        const double len = std::hypot(dx, dy);
        if (!(len > 1e-12) || !std::isfinite(len)) continue;
        const double nx = -dy / len, ny = dx / len;
        if (h0 <= 0.0 && h1 > 0.0) {
            add(a.x, a.y);
            add(b.x + nx * h1, b.y + ny * h1);
            add(b.x - nx * h1, b.y - ny * h1);
        } else if (h0 > 0.0 && h1 <= 0.0) {
            add(a.x + nx * h0, a.y + ny * h0);
            add(b.x, b.y);
            add(a.x - nx * h0, a.y - ny * h0);
        } else {
            add(a.x + nx * h0, a.y + ny * h0);
            add(b.x + nx * h1, b.y + ny * h1);
            add(b.x - nx * h1, b.y - ny * h1);
            add(a.x - nx * h0, a.y - ny * h0);
        }
    }

    const std::size_t first = e.closed ? 0 : 1;
    const std::size_t last = e.closed ? n : n - 1;
    for (std::size_t i = first; i < last; ++i) {
        const double h = std::max(ew[(i + n - 1) % n], sw[i]) * 0.5;
        if (!(h > 0.0) || !std::isfinite(h)) continue;
        const Vec2 c = vx(i);
        add(c.x - h, c.y); add(c.x + h, c.y); add(c.x, c.y - h); add(c.x, c.y + h);
    }
}

void Accumulate(const EntityInfo& e, SvgShape shape, Box3& box, FramePoints* pts) {
    switch (shape) {
        case SvgShape::kLine:
            AddFrame(box, pts, ToVec2(e.start)); AddFrame(box, pts, ToVec2(e.end));
            break;
        case SvgShape::kCircle:
            AddFrame(box, pts, dwg::core::Vec3{e.center.x - e.radius, e.center.y - e.radius, 0.0}); AddFrame(box, pts, dwg::core::Vec3{e.center.x + e.radius, e.center.y + e.radius, 0.0});
            break;
        case SvgShape::kArc:
            AddArcTight(box, pts, e);
            break;
        case SvgShape::kPoint:
        case SvgShape::kInsertMarker:
            AddFrame(box, pts, ToVec2(e.center));
            break;
        case SvgShape::kShape: {

            const auto strokes = ShapeStrokesOf(e);
            if (strokes.empty()) {
                AddFrame(box, pts, ToVec2(e.center));
                break;
            }
            for (const auto& stroke_points : strokes)
                for (const auto& p : stroke_points) AddFrame(box, pts, p);
            break;
        }
        case SvgShape::kPolyline:
        case SvgShape::kPolygon:

            if (shape == SvgShape::kPolyline && e.type == "Spline" && !e.spline_nurbs) {
                std::vector<Vec2> fit_pts;
                if (SampleFitSplinePoints(e, &fit_pts))
                    for (const auto& p : fit_pts) AddFrame(box, pts, p);
            }
            for (const auto& v : e.vertices) AddFrame(box, pts, ToVec2(v));
            if (e.type == "LwPolyline" || e.type == "Polyline2D")
                AccumulateWidePolylineExtent(e, box, pts);
            break;
        case SvgShape::kHatch: {

            bool any = false;
            for (const auto& ring : e.hatch_rings)
                for (const auto& v : ring) {
                    AddFrame(box, pts, ToVec2(v));
                    any = true;
                }
            for (const auto& [a, b] : e.hatch_pattern_segments) {
                AddFrame(box, pts, ToVec2(a)); AddFrame(box, pts, ToVec2(b));
                any = true;
            }
            if (!any)
                for (const auto& v : e.vertices) AddFrame(box, pts, ToVec2(v));
            break;
        }
        case SvgShape::kText: {

            const auto& anchor = TextAnchorOf(e);
            AddFrame(box, pts, ToVec2(anchor));
            const auto ink = dwg::rendering::TextInkBoxWorld(MakeTextRequest(e));
            if (ink.IsValid()) {
                AddFrame(box, pts, ink.Min()); AddFrame(box, pts, ink.Max());
            }
            break;
        }
        case SvgShape::kRect: {
            const double hw = e.width * 0.5; const double hh = e.height * 0.5;
            AddFrame(box, pts, dwg::core::Vec3{e.center.x - hw, e.center.y - hh, 0.0}); AddFrame(box, pts, dwg::core::Vec3{e.center.x + hw, e.center.y + hh, 0.0});
            break;
        }
        case SvgShape::kTable: {
            const auto [w, h] = TableSize(e); const auto basis = TableBasisOf(e);
            if (basis.rotated) {
                AddFrame(box, pts, basis.Apply(0.0, 0.0)); AddFrame(box, pts, basis.Apply(w, 0.0));
                AddFrame(box, pts, basis.Apply(w, h)); AddFrame(box, pts, basis.Apply(0.0, h));
            } else {
                AddFrame(box, pts, dwg::core::Vec3{e.center.x, e.center.y, 0.0}); AddFrame(box, pts, dwg::core::Vec3{e.center.x + w, e.center.y - h, 0.0});
            }
            break;
        }
        case SvgShape::kDimension: {
            for (const auto& v : e.vertices) AddFrame(box, pts, ToVec2(v));

            if (e.center.x != 0.0 || e.center.y != 0.0) AddFrame(box, pts, ToVec2(e.center));

            if (const auto plan = PlanDimension(e)) {
                for (const auto& seg : plan->lines) {
                    AddFrame(box, pts, ToVec2(seg.a)); AddFrame(box, pts, ToVec2(seg.b));
                }
                for (const auto& ar : plan->arrows) {
                    for (const auto& p : DimensionArrowRing(ar, plan->arrow_length))
                        AddFrame(box, pts, ToVec2(p));
                }
                const double th = e.dim_text_height > 0.0 ? e.dim_text_height : 2.5;
                AddFrame(box, pts, ToVec2(plan->text_pos)); AddFrame(box, pts, dwg::core::Vec3{plan->text_pos.x + th * 4.0, plan->text_pos.y + th, 0.0});
            }
            break;
        }
        case SvgShape::kTolerance:
            AddFrame(box, pts, ToVec2(e.center)); AddFrame(box, pts, dwg::core::Vec3{e.center.x + 1.0, e.center.y + 0.5, 0.0});
            break;
        case SvgShape::kEllipse:

            AddEllipseArcTight(box, pts, e);
            break;
        case SvgShape::kMLeader:

            for (const auto& node : e.mleader_nodes) {
                for (const auto& line : node.lines)
                    for (const auto& p : line.points) box.Add(ToVec2(p)); if (node.has_landing) box.Add(ToVec2(node.dogleg_from));
            }
            for (const auto& p : e.mleader_flat_points) box.Add(ToVec2(p));
            {
                const double th = e.mleader_text_height > 0.0 ? e.mleader_text_height : 1.0;
                box.Add(ToVec2(e.mleader_content_pos));
                box.Add(dwg::core::Vec3{e.mleader_content_pos.x + th * 4.0,
                                        e.mleader_content_pos.y + th, 0.0});
            }
            break;
        case SvgShape::kSkip:
            break;
    }
}

void AnchorDegenerateBox(Box3& box) {

    if (box.IsValid() && !(box.Width() < 1e-9)) return;
    constexpr double kHalfExtent = 100.0; const double cx = box.IsValid() ? (box.MinX() + box.MaxX()) * 0.5 : 0.0;
    const double cy = box.IsValid() ? (box.MinY() + box.MaxY()) * 0.5 : 0.0; Box3 anchored;
    anchored.Add(dwg::core::Vec3{cx - kHalfExtent, cy - kHalfExtent, 0.0}); anchored.Add(dwg::core::Vec3{cx + kHalfExtent, cy + kHalfExtent, 0.0});
    box = anchored;
}

Box3 FrameBoxOf(std::span<const EntityInfo> entities, std::span<const SvgShape> shapes,
                bool* blue_used, const Box3* acad_extents) {
    Box3 content;
    Box3 blue;
    FramePoints pts;
    for (std::size_t i = 0; i < entities.size(); ++i) {
        if (shapes[i] == SvgShape::kSkip) continue;
        Accumulate(entities[i], shapes[i], content, &pts);

        if (InkOf(entities[i], false) == kBlueInk)
            Accumulate(entities[i], shapes[i], blue, nullptr);
    }
    if (blue_used != nullptr) *blue_used = blue.IsValid();

    if (acad_extents != nullptr && acad_extents->IsValid() &&
        acad_extents->Width() > 1e-9 && acad_extents->Height() > 1e-9)
        return *acad_extents;
    if (!blue.IsValid()) return RobustFrameBox(pts, content);

    if (!content.IsValid() ||
        (blue.Contains(content.Min(), 1e-9) && blue.Contains(content.Max(), 1e-9)))
        return blue;
    return RobustFrameBox(pts, content);
}

Box3 AcadModelExtents(const Database& db) {
    Box3 box;
    for (const auto& t : db.TableObjects()) {
        if (t.kind != "Layout" || t.layout_name != "Model") continue;
        if (!(t.ext_max_x > t.ext_min_x) || !(t.ext_max_y > t.ext_min_y)) continue;
        box.Add(dwg::core::Vec3{t.ext_min_x, t.ext_min_y, 0.0});
        box.Add(dwg::core::Vec3{t.ext_max_x, t.ext_max_y, 0.0});
    }
    return box;
}

void ProjectAll(std::span<const EntityInfo> entities, std::span<const SvgShape> shapes,
                DrawDevice& dev, SvgRenderStats& out, double scale, bool dark,
                int pdmode, double marker_radius_override) {
    Stroke stroke;
    const bool sized_point_marker = !std::isnan(marker_radius_override);
    const double marker_radius =
        sized_point_marker ? marker_radius_override : MarkerRadiusWorld(scale);
    for (std::size_t i = 0; i < entities.size(); ++i) {
        const bool drew = Project(entities[i], shapes[i], dev, stroke, marker_radius, dark,
                                  pdmode, sized_point_marker);
        if (drew) {
            ++out.entities_drawn;

            if (InkOf(entities[i], false) != 0) ++out.entities_colored;
            if (shapes[i] == SvgShape::kInsertMarker) ++out.placeholder_entities;

            if (shapes[i] == SvgShape::kHatch)
                out.hatch_pattern_segments += entities[i].hatch_pattern_segments.size();
        } else {
            ++out.entities_skipped;
            ++out.skipped_by_type[entities[i].type];
        }
    }
}

bool ErasesCanvas(const EntityInfo& e, bool dark) noexcept {
    if (!e.has_true_color) return false;
    return (e.true_color & 0xFFFFFFu) == (dark ? 0x000000u : 0xFFFFFFu);
}

void SinkErasingInk(std::vector<EntityInfo>& entities, std::vector<SvgShape>& shapes,
                    bool dark) {
    const std::size_t n = entities.size();
    std::size_t erase_count = 0;
    for (std::size_t i = 0; i < n; ++i)
        if (ErasesCanvas(entities[i], dark)) ++erase_count;
    if (erase_count == 0 || erase_count == n) return;
    std::vector<EntityInfo> sunk_entities;
    std::vector<SvgShape> sunk_shapes;
    sunk_entities.reserve(n);
    sunk_shapes.reserve(n);
    for (std::size_t i = 0; i < n; ++i)
        if (ErasesCanvas(entities[i], dark)) {
            sunk_entities.push_back(std::move(entities[i]));
            sunk_shapes.push_back(shapes[i]);
        }
    for (std::size_t i = 0; i < n; ++i)
        if (!ErasesCanvas(entities[i], dark)) {
            sunk_entities.push_back(std::move(entities[i]));
            sunk_shapes.push_back(shapes[i]);
        }
    entities = std::move(sunk_entities);
    shapes = std::move(sunk_shapes);
}

std::pair<std::vector<EntityInfo>, std::vector<SvgShape>> BuildRenderList(
    std::span<const EntityInfo> entities, std::span<const BlockHeaderInfo> blocks,
    SvgRenderStats& out, const std::vector<std::string>* only_layers,
    const std::vector<int>* only_colors, const std::vector<std::string>* hidden_layers,
    bool dark, const std::vector<std::uint64_t>* owner_roots,
    bool owner_roots_exclude, const LayerRenderPlan* layer_plan,
    bool exclude_paper_space,
    const std::vector<std::uint64_t>* hidden_handles,
    const std::vector<std::uint64_t>* draw_order) {

    std::vector<EntityInfo> dim_text_owned = WithDimBlockTexts(entities, blocks);
    if (!dim_text_owned.empty()) entities = dim_text_owned;

    std::vector<EntityInfo> model_only;
    if (exclude_paper_space && !blocks.empty()) {
        std::vector<std::uint64_t> paper_roots;
        for (const auto& b : blocks) {
            if (b.name.size() < 12) continue;
            bool paper = true;
            static constexpr char kPaper[] = "*paper_space";
            for (std::size_t i = 0; i < 12; ++i) {
                unsigned char c = static_cast<unsigned char>(b.name[i]);
                const char lowered = static_cast<char>(
                    (c >= 'A' && c <= 'Z') ? (c - 'A' + 'a') : c);
                if (lowered != kPaper[i]) { paper = false; break; }
            }
            if (paper) paper_roots.push_back(b.handle);
        }
        if (!paper_roots.empty()) {

            bool any_excluded = false;
            for (const auto& e : entities) {
                if (e.ent_mode == 1) { any_excluded = true; break; }
                if (e.owner_handle != 0 &&
                    std::find(paper_roots.begin(), paper_roots.end(), e.owner_handle) !=
                        paper_roots.end()) {
                    any_excluded = true;
                    break;
                }
            }
            if (any_excluded) {
                model_only.reserve(entities.size());
                for (const auto& e : entities) {
                    if (e.ent_mode == 1) continue;
                    if (e.owner_handle != 0 &&
                        std::find(paper_roots.begin(), paper_roots.end(), e.owner_handle) !=
                            paper_roots.end())
                        continue;
                    model_only.push_back(e);
                }
                entities = model_only;
            }
        }
    }
    std::vector<EntityInfo> render_entities;
    std::vector<SvgShape> render_shapes;
    ExpandForRender(entities, blocks, render_entities, render_shapes, out, only_layers,
                    only_colors, hidden_layers, nullptr, owner_roots, owner_roots_exclude,
                    layer_plan, nullptr, hidden_handles, draw_order);
    SinkErasingInk(render_entities, render_shapes, dark);
    return {std::move(render_entities), std::move(render_shapes)};
}

LayerRenderPlan LayerPlanFor(const Database& db) {
    LayerRenderPlan plan;
    for (const auto& t : db.TableObjects())
        if (t.kind == "Layer" && !t.render_visible) {
            plan.hidden_layer_handles.insert(t.handle);
            if (t.frozen) plan.frozen_layer_handles.insert(t.handle);
        }
    plan.split_off_frozen = true;
    return plan;
}

void DecomposeOwnerFilter(const PngLayerFilter* filter,
                          const std::vector<std::uint64_t>** owner_roots,
                          bool* owner_roots_exclude) {
    if (filter != nullptr && filter->owner_mode != PngLayerFilter::OwnerRootMode::kAll &&
        !filter->owner_roots.empty()) {
        *owner_roots = &filter->owner_roots;
        *owner_roots_exclude = filter->owner_mode == PngLayerFilter::OwnerRootMode::kExclude;
    }
}

}

using namespace svg_internal;

namespace detail {

void AccumulateSvgShape(const EntityInfo& e, SvgShape shape, Box3& box) {
    Accumulate(e, shape, box, nullptr);
}

bool ProjectToDevice(const EntityInfo& e, SvgShape shape, dwg::rendering::DrawDevice& dev,
                     const dwg::rendering::StrokeStyle& stroke) {
    return Project(e, shape, dev, stroke);
}

}

SvgShape SvgShapeOf(const EntityInfo& e) noexcept {
    const std::string& t = e.type;
    if (t == "Line" || t == "Ray" || t == "XLine") return SvgShape::kLine;
    if (t == "Circle") return SvgShape::kCircle;
    if (t == "Arc") return SvgShape::kArc;
    if (t == "Point") return SvgShape::kPoint;
    if (t == "Shape") return SvgShape::kShape;
    if (t == "LwPolyline" || t == "Polyline2D" || t == "Polyline3D" ||
        t == "Spline" || t == "Leader" || t == "Mline")
        return SvgShape::kPolyline;

    if (t == "Region" || t == "Solid3d" || t == "Body") return SvgShape::kSkip;

    if (t == "Mesh") return SvgShape::kPolyline;
    if (t == "Hatch") return SvgShape::kHatch;
    if (t == "Solid" || t == "Trace" || t == "3dFace") return SvgShape::kPolygon;
    if (t == "Text" || t == "MText" || t == "Attrib") return SvgShape::kText;

    if (t == "AttDef") return SvgShape::kSkip;
    if (t == "Viewport") return SvgShape::kSkip;
    if (t == "Ellipse") return SvgShape::kEllipse;
    if (t == "Table") return SvgShape::kTable;
    if (t == "Insert" || t == "MInsert") return SvgShape::kInsertMarker;
    if (t == "Dimension") return SvgShape::kDimension;
    if (t == "Tolerance") return SvgShape::kTolerance;
    if (t == "MLeader") return SvgShape::kMLeader;

    return SvgShape::kSkip;
}

namespace svg_internal {

std::string RenderSvgFromEntitiesImpl(std::span<const EntityInfo> entities,
                                      std::span<const BlockHeaderInfo> blocks,
                                      SvgRenderStats* stats,
                                      const std::vector<std::string>* only_layers,
                                      const std::vector<int>* only_colors,
                                      const std::vector<std::string>* hidden_layers,
                                      bool dark, int pdmode,
                                      const std::vector<std::uint64_t>* owner_roots,
                                      bool owner_roots_exclude,
                                      const LayerRenderPlan* layer_plan,
                                      const Box3* acad_extents,
                                      const std::vector<std::uint64_t>* hidden_handles,
                                      const std::vector<std::uint64_t>* draw_order,
                                      double point_size) {
    SvgRenderStats local;
    SvgRenderStats& out = stats != nullptr ? *stats : local;
    out = SvgRenderStats{};
    out.entities_seen = entities.size();

    dwg::rendering::RenderOptions options;
    options.dark = dark;
    options.point_mode = pdmode;
    auto dev = dwg::rendering::CreateSvgDevice(options);
    RenderListToDevice(entities, blocks, *dev, out, only_layers, only_colors, hidden_layers,
                       dark, pdmode, owner_roots, owner_roots_exclude, layer_plan, acad_extents,
                       hidden_handles, draw_order, point_size);
    out.elements = dev->ElementCount();
    return dev->Result();
}

void RenderListToDevice(std::span<const EntityInfo> entities,
                        std::span<const BlockHeaderInfo> blocks,
                        DrawDevice& device,
                        SvgRenderStats& out,
                        const std::vector<std::string>* only_layers,
                        const std::vector<int>* only_colors,
                        const std::vector<std::string>* hidden_layers,
                        bool dark, int pdmode,
                        const std::vector<std::uint64_t>* owner_roots,
                        bool owner_roots_exclude,
                        const LayerRenderPlan* layer_plan,
                        const Box3* acad_extents,
                        const std::vector<std::uint64_t>* hidden_handles,
                        const std::vector<std::uint64_t>* draw_order,
                        double point_size) {
    auto [render_entities, shapes] = BuildRenderList(entities, blocks, out, only_layers,
                                                     only_colors, hidden_layers, dark,
                                                     owner_roots, owner_roots_exclude,
                                                     layer_plan, true, hidden_handles,
                                                     draw_order);
    SampleZeroWidthBulgePolylines(render_entities, shapes);

    Box3 box = FrameBoxOf(render_entities, shapes, &out.blue_frame_used, acad_extents);

    AnchorDegenerateBox(box);

    double svg_scale = kScale;
    double content_w = kScale;
    double content_h = kScale;
    if (box.IsValid()) {
        content_w = box.Width();
        content_h = box.Height();
        if (content_w > 0.0 && content_h > 0.0) {
            svg_scale = std::min(kScale / content_w, kScale / content_h);
        }
        const double d = kMargin / svg_scale;
        box.Add(dwg::core::Vec3{box.MinX() - d, box.MinY() - d, 0.0});
        box.Add(dwg::core::Vec3{box.MaxX() + d, box.MaxY() + d, 0.0});
    }

    dwg::rendering::Viewport vp;
    vp.world_bounds = box;
    vp.output_width = content_w * svg_scale + 2.0 * kMargin;
    vp.output_height = content_h * svg_scale + 2.0 * kMargin;
    vp.scale = svg_scale;

    const double marker_radius_override =
        !std::isnan(point_size)
            ? PointMarkerRadiusWorld(point_size, box.IsValid() ? box.Height() : 0.0)
            : std::numeric_limits<double>::quiet_NaN();
    device.BeginPass(vp);
    ProjectAll(render_entities, shapes, device, out, svg_scale, dark, pdmode,
               marker_radius_override);
    device.EndPass();

    out.scale = svg_scale;
    out.margin = kMargin;
}
}

std::string RenderSvgFromEntities(std::span<const EntityInfo> entities,
                                  std::span<const BlockHeaderInfo> blocks,
                                  SvgRenderStats* stats, bool dark, int pdmode) {
    return RenderSvgFromEntitiesImpl(entities, blocks, stats, nullptr, nullptr, nullptr, dark,
                                     pdmode, nullptr, false);
}

std::string RenderSvgFromEntities(std::span<const EntityInfo> entities, SvgRenderStats* stats,
                                  bool dark) {

    return RenderSvgFromEntitiesImpl(entities, std::span<const BlockHeaderInfo>{}, stats,
                                     nullptr, nullptr, nullptr, dark, 0, nullptr, false);
}

std::string RenderSvg(const Database& db, SvgRenderStats* stats, bool dark) {

    const LayerRenderPlan plan = LayerPlanFor(db);

    const Box3 acad = AcadModelExtents(db);
    return RenderSvgFromEntitiesImpl(db.Entities(), db.BlockHeaders(), stats, nullptr, nullptr,
                                     nullptr, dark, db.PointMode(), nullptr, false, &plan,
                                     &acad, nullptr, nullptr, db.PointSize());
}

bool WriteSvgFile(const Database& db, const std::string& path, SvgRenderStats* stats,
                  bool dark) {
    return svg_internal::WriteTextAtomically(path, RenderSvg(db, stats, dark));
}

bool WriteSvgLayeredFile(const Database& db, const std::string& path,
                         const PngLayerFilter& filter, SvgRenderStats* stats, bool dark) {
    const std::vector<std::uint64_t>* owner_roots = nullptr;
    bool owner_roots_exclude = false;
    DecomposeOwnerFilter(&filter, &owner_roots, &owner_roots_exclude);

    const LayerRenderPlan plan = LayerPlanFor(db);

    if (filter.owner_mode == PngLayerFilter::OwnerRootMode::kInclude &&
        !filter.owner_roots.empty()) {
        return svg_internal::WriteTextAtomically(
            path, RenderSvgLayoutPageImpl(db.Entities(), db.BlockHeaders(), stats,
                                          &filter.layers, &filter.colors,
                                          &filter.hidden_layers, dark,
                                          db.PointMode(), &filter.owner_roots, &plan));
    }
    return svg_internal::WriteTextAtomically(path, RenderSvgFromEntitiesImpl(db.Entities(), db.BlockHeaders(),
                                                               stats, &filter.layers,
                                                               &filter.colors,
                                                               &filter.hidden_layers, dark,
                                                               db.PointMode(), owner_roots,
                                                               owner_roots_exclude, &plan,
                                                               nullptr, &filter.hidden_handles,
                                                               &filter.draw_order,
                                                               db.PointSize()));
}

}
