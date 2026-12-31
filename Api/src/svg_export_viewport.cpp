#include "svg_export_internal.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "dwg/api/block_expand.hpp"
#include "dwg/api/database.hpp"
#include "dwg/rendering/device_factory.hpp"
#include "dwg/rendering/svg_device.hpp"

namespace dwg::api {
namespace {

using svg_internal::AnchorDegenerateBox;
using svg_internal::Box3;
using svg_internal::BuildRenderList;
using svg_internal::FrameBoxOf;
using svg_internal::kMargin;
using svg_internal::kScale;
using svg_internal::ProjectAll;

bool NameHasPrefixCi(const std::string& name, std::string_view prefix) noexcept {
    if (name.size() < prefix.size()) return false;
    for (std::size_t i = 0; i < prefix.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(name[i]);
        const char lowered = static_cast<char>((c >= 'A' && c <= 'Z') ? (c - 'A' + 'a') : c);
        if (lowered != prefix[i]) return false;
    }
    return true;
}

std::uint64_t FindLayoutRoot(std::span<const BlockHeaderInfo> blocks,
                             std::string_view lower_prefix) noexcept {
    for (const auto& b : blocks)
        if (NameHasPrefixCi(b.name, lower_prefix)) return b.handle;
    return 0;
}

[[nodiscard]] BlockXform MakeViewportCameraXform(const EntityInfo& vport) noexcept {
    const double s = vport.height / vport.vport_view_size;
    const double cs = std::cos(vport.vport_twist);
    const double sn = std::sin(vport.vport_twist);
    BlockXform xf;
    xf.a = s * cs;
    xf.b = -s * sn;
    xf.c = s * sn;
    xf.d = s * cs;

    xf.tx = vport.center.x - (xf.a * vport.vport_view_center.x + xf.c * vport.vport_view_center.y);
    xf.ty = vport.center.y - (xf.b * vport.vport_view_center.x + xf.d * vport.vport_view_center.y);
    return xf;
}

[[nodiscard]] EntityInfo TransformEntityForViewport(const EntityInfo& e, const BlockXform& xf) {
    EntityInfo out = TransformInfo(e, xf);
    const double theta = std::atan2(xf.b, xf.a);
    if (std::abs(theta) > 1e-12 && SvgShapeOf(e) == SvgShape::kArc) {
        out.start_angle += theta;
        out.end_angle += theta;
    }
    return out;
}

}

namespace svg_internal {

std::optional<LayoutPagePlan> PlanLayoutPage(std::span<const EntityInfo> entities,
                                             std::span<const BlockHeaderInfo> blocks,
                                             SvgRenderStats& out,
                                             const std::vector<std::string>* only_layers,
                                             const std::vector<int>* only_colors,
                                             const std::vector<std::string>* hidden_layers,
                                             const std::vector<std::uint64_t>* paper_roots,
                                             const LayerRenderPlan* layer_plan) {
    const std::uint64_t model_root = FindLayoutRoot(blocks, "*model_space");
    if (model_root == 0) return std::nullopt;

    std::vector<std::uint64_t> auto_paper;
    if (paper_roots == nullptr || paper_roots->empty()) {
        for (const auto& b : blocks)
            if (NameHasPrefixCi(b.name, "*paper_space")) auto_paper.push_back(b.handle);
        if (auto_paper.empty()) return std::nullopt;
        paper_roots = &auto_paper;
    }

    out = SvgRenderStats{};
    out.entities_seen = entities.size();

    const std::vector<std::uint64_t> model_roots{model_root};
    auto [paper, paper_shapes] = BuildRenderList(entities, blocks, out, only_layers,
                                                 only_colors, hidden_layers, false,
                                                 paper_roots, false, layer_plan);

    SampleZeroWidthBulgePolylines(paper, paper_shapes);

    std::vector<EntityInfo> vports;
    std::vector<std::uint64_t> paper_root_with_viewport;
    std::vector<std::uint64_t> main_viewport_seen;
    for (const auto& e : entities) {
        if (e.is_erased || e.type != "Viewport") continue;
        if (std::find(paper_roots->begin(), paper_roots->end(), e.owner_handle) ==
            paper_roots->end())
            continue;
        if (std::find(paper_root_with_viewport.begin(), paper_root_with_viewport.end(),
                      e.owner_handle) == paper_root_with_viewport.end())
            paper_root_with_viewport.push_back(e.owner_handle);
        if (std::find(main_viewport_seen.begin(), main_viewport_seen.end(), e.owner_handle) ==
            main_viewport_seen.end()) {
            main_viewport_seen.push_back(e.owner_handle);
            continue;
        }
        if (e.width <= 0.0 || e.height <= 0.0 || e.vport_view_size <= 0.0) continue;
        vports.push_back(e);
    }

    if (paper_root_with_viewport.empty()) return std::nullopt;

    auto [model, model_shapes] = BuildRenderList(entities, blocks, out, only_layers,
                                                 only_colors, hidden_layers, false,
                                                 &model_roots, false, layer_plan);

    SampleZeroWidthBulgePolylines(model, model_shapes);
    out.expanded_entities = paper.size() + model.size();

    std::vector<EntityInfo> frame_entities(paper.begin(), paper.end());
    std::vector<SvgShape> frame_shapes(paper_shapes.begin(), paper_shapes.end());
    for (const auto& v : vports) {
        frame_entities.push_back(v);
        frame_shapes.push_back(SvgShape::kRect);
    }
    LayoutPagePlan plan;
    plan.frame_box = FrameBoxOf(frame_entities, frame_shapes);
    AnchorDegenerateBox(plan.frame_box);
    plan.paper = std::move(paper);
    plan.paper_shapes = std::move(paper_shapes);
    plan.model = std::move(model);
    plan.model_shapes = std::move(model_shapes);

    for (const EntityInfo& v : vports) {
        LayoutPagePlan::View view;
        view.lo = Vec2{v.center.x - v.width * 0.5, v.center.y - v.height * 0.5};
        view.hi = Vec2{v.center.x + v.width * 0.5, v.center.y + v.height * 0.5};
        const BlockXform xf = MakeViewportCameraXform(v);
        view.model_xformed.reserve(plan.model.size());
        view.model_shapes.reserve(plan.model_shapes.size());
        for (std::size_t j = 0; j < plan.model.size(); ++j) {
            view.model_xformed.push_back(TransformEntityForViewport(plan.model[j], xf));
            view.model_shapes.push_back(plan.model_shapes[j]);
        }
        plan.views.push_back(std::move(view));
    }
    return plan;
}

void EmitLayoutPage(DrawDevice& dev, const LayoutPagePlan& plan, SvgRenderStats& out,
                    double scale, bool dark, int pdmode) {
    for (const LayoutPagePlan::View& v : plan.views) {
        dev.PushClipRect(v.lo, v.hi);
        ProjectAll(v.model_xformed, v.model_shapes, dev, out, scale, dark, pdmode);
        dev.PopClip();
    }
    ProjectAll(plan.paper, plan.paper_shapes, dev, out, scale, dark, pdmode);
}

std::string RenderSvgLayoutPageImpl(std::span<const EntityInfo> entities,
                                    std::span<const BlockHeaderInfo> blocks,
                                    SvgRenderStats* stats,
                                    const std::vector<std::string>* only_layers,
                                    const std::vector<int>* only_colors,
                                    const std::vector<std::string>* hidden_layers, bool dark,
                                    int pdmode, const std::vector<std::uint64_t>* paper_roots,
                                    const LayerRenderPlan* layer_plan) {
    SvgRenderStats local;
    SvgRenderStats& out = stats != nullptr ? *stats : local;

    const bool layered = paper_roots != nullptr && !paper_roots->empty();
    auto fallback = [&]() {
        return svg_internal::RenderSvgFromEntitiesImpl(entities, blocks, stats, only_layers,
                                                       only_colors, hidden_layers, dark,
                                                       pdmode,
                                                       layered ? paper_roots : nullptr,
                                                       false, layer_plan);
    };

    auto plan = PlanLayoutPage(entities, blocks, out, only_layers, only_colors,
                               hidden_layers, paper_roots, layer_plan);
    if (!plan) return fallback();

    Box3 box = plan->frame_box;
    double svg_scale = kScale;
    double content_w = kScale;
    double content_h = kScale;
    if (box.IsValid()) {
        content_w = box.Width();
        content_h = box.Height();
        if (content_w > 0.0 && content_h > 0.0)
            svg_scale = std::min(kScale / content_w, kScale / content_h);
        const double d = kMargin / svg_scale;
        box.Add(dwg::core::Vec3{box.MinX() - d, box.MinY() - d, 0.0});
        box.Add(dwg::core::Vec3{box.MaxX() + d, box.MaxY() + d, 0.0});
    }
    dwg::rendering::Viewport vp;
    vp.world_bounds = box;
    vp.output_width = content_w * svg_scale + 2.0 * kMargin;
    vp.output_height = content_h * svg_scale + 2.0 * kMargin;
    vp.scale = svg_scale;

    dwg::rendering::RenderOptions options;
    options.dark = dark;
    options.point_mode = pdmode;
    auto dev = dwg::rendering::CreateSvgDevice(options);
    dev->BeginPass(vp);

    EmitLayoutPage(*dev, *plan, out, svg_scale, dark, pdmode);
    dev->EndPass();

    out.elements = dev->ElementCount();
    out.scale = svg_scale;
    out.margin = kMargin;
    return dev->Result();
}

}

std::string RenderSvgLayoutPage(const Database& db, SvgRenderStats* stats, bool dark) {

    const LayerRenderPlan layer_plan = svg_internal::LayerPlanFor(db);
    return svg_internal::RenderSvgLayoutPageImpl(db.Entities(), db.BlockHeaders(), stats,
                                                 nullptr, nullptr, nullptr, dark,
                                                 db.PointMode(), nullptr, &layer_plan);
}
std::string RenderSvgLayoutPage(std::span<const EntityInfo> entities,
                                std::span<const BlockHeaderInfo> blocks, SvgRenderStats* stats,
                                bool dark) {
    return svg_internal::RenderSvgLayoutPageImpl(entities, blocks, stats, nullptr, nullptr,
                                                 nullptr, dark, 0, nullptr);
}

}
