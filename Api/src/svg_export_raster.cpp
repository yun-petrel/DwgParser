#include "svg_export_internal.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "dwg/api/database.hpp"
#include "dwg/api/pdf_export.hpp"
#include "dwg/api/png_export.hpp"
#include "dwg/api/svg_export.hpp"
#include "dwg/rendering/device_factory.hpp"
#include "dwg/rendering/pdf_device.hpp"
#include "dwg/rendering/png_encoder.hpp"
#include "dwg/rendering/raster_device.hpp"

namespace dwg::api {

using namespace svg_internal;

Bounds FitBoundsToCanvas(const Bounds& box, int width, int height) {
    if (!box.valid || box.Width() <= 0.0 || box.Height() <= 0.0 ||
        width <= 0 || height <= 0)
        return box;
    const double canvas_aspect = static_cast<double>(width) / static_cast<double>(height);
    const double box_aspect = box.Width() / box.Height();
    Bounds out = box;
    if (box_aspect > canvas_aspect) {
        const double pad = (box.Width() / canvas_aspect - box.Height()) * 0.5;
        out.min_y -= pad;
        out.max_y += pad;
    } else if (box_aspect < canvas_aspect) {
        const double pad = (box.Height() * canvas_aspect - box.Width()) * 0.5;
        out.min_x -= pad;
        out.max_x += pad;
    }
    return out;
}

namespace {

std::string BuildPdfString(const Database& db, SvgRenderStats& out,
                           const std::vector<std::string>* only_layers,
                           const std::vector<int>* only_colors, bool dark = false,
                           int pdmode = 0,
                           const std::vector<std::uint64_t>* owner_roots = nullptr,
                           bool owner_roots_exclude = false,
                           double point_size = std::numeric_limits<double>::quiet_NaN()) {
    const auto& entities = db.Entities();
    out = SvgRenderStats{};
    out.entities_seen = entities.size();

    const LayerRenderPlan layer_plan = svg_internal::LayerPlanFor(db);
    auto [render_entities, shapes] = BuildRenderList(entities, db.BlockHeaders(), out, only_layers,
                                                     only_colors, nullptr, dark, owner_roots,
                                                     owner_roots_exclude, &layer_plan, true);
    SampleZeroWidthBulgePolylines(render_entities, shapes);

    const Box3 acad = svg_internal::AcadModelExtents(db);
    Box3 box = FrameBoxOf(render_entities, shapes, &out.blue_frame_used, &acad);

    AnchorDegenerateBox(box);

    double pdf_scale = kScale;
    double pdf_content_w = kScale;
    double pdf_content_h = kScale;
    if (box.IsValid()) {
        pdf_content_w = box.Width();
        pdf_content_h = box.Height();
        if (pdf_content_w > 0.0 && pdf_content_h > 0.0) {
            pdf_scale = std::min(kScale / pdf_content_w, kScale / pdf_content_h);
        }
        const double d = kMargin / pdf_scale;
        box.Add(dwg::core::Vec3{box.MinX() - d, box.MinY() - d, 0.0});
        box.Add(dwg::core::Vec3{box.MaxX() + d, box.MaxY() + d, 0.0});
    }

    dwg::rendering::Viewport vp;
    vp.world_bounds = box;
    vp.output_width = pdf_content_w * pdf_scale + 2.0 * kMargin;
    vp.output_height = pdf_content_h * pdf_scale + 2.0 * kMargin;
    vp.scale = pdf_scale;

    const double marker_radius_override =
        !std::isnan(point_size)
            ? PointMarkerRadiusWorld(point_size, box.IsValid() ? box.Height() : 0.0)
            : std::numeric_limits<double>::quiet_NaN();
    dwg::rendering::RenderOptions options;
    options.dark = dark;
    options.point_mode = pdmode;
    auto dev = dwg::rendering::CreatePdfDevice(options);
    dev->BeginPass(vp);
    ProjectAll(render_entities, shapes, *dev, out, pdf_scale, dark, pdmode,
               marker_radius_override);
    dev->EndPass();

    out.elements = dev->ElementCount();
    out.scale = pdf_scale;
    out.margin = kMargin;
    return dev->Result();
}

bool WritePdfWithLayerFilter(const Database& db, const std::string& path,
                             SvgRenderStats* stats, const std::vector<std::string>* only_layers,
                             const std::vector<int>* only_colors, bool dark = false,
                             int pdmode = 0,
                             const std::vector<std::uint64_t>* owner_roots = nullptr,
                             bool owner_roots_exclude = false,
                             double point_size = std::numeric_limits<double>::quiet_NaN()) {
    SvgRenderStats local;
    SvgRenderStats& out = stats != nullptr ? *stats : local;
    return WriteTextAtomically(
        path, BuildPdfString(db, out, only_layers, only_colors, dark, pdmode, owner_roots,
                             owner_roots_exclude, point_size));
}

}

bool WritePdfFile(const Database& db, const std::string& path, SvgRenderStats* stats,
                  bool dark) {
    return WritePdfWithLayerFilter(db, path, stats, nullptr, nullptr, dark, db.PointMode(),
                                   nullptr, false, db.PointSize());
}

bool WritePdfLayeredFile(const Database& db, const std::string& path,
                         const PngLayerFilter& filter, SvgRenderStats* stats, bool dark) {
    const std::vector<std::uint64_t>* owner_roots = nullptr;
    bool owner_roots_exclude = false;
    DecomposeOwnerFilter(&filter, &owner_roots, &owner_roots_exclude);
    return WritePdfWithLayerFilter(db, path, stats, &filter.layers, &filter.colors, dark,
                                   db.PointMode(), owner_roots, owner_roots_exclude,
                                   db.PointSize());
}

namespace {

bool RenderRgbCore(const Database& db, int width, int height, const Bounds* world_box,
                   const PngLayerFilter* filter, SvgRenderStats* stats,
                   std::vector<std::uint8_t>* out_rgb, bool dark = false, int pdmode = 0,
                   bool show_lineweight = true,
                   double point_size = std::numeric_limits<double>::quiet_NaN()) {
    const auto& entities = db.Entities();
    SvgRenderStats local;
    SvgRenderStats& out = stats != nullptr ? *stats : local;
    out = SvgRenderStats{};
    out.entities_seen = entities.size();

    const std::vector<std::uint64_t>* owner_roots = nullptr;
    bool owner_roots_exclude = false;
    DecomposeOwnerFilter(filter, &owner_roots, &owner_roots_exclude);

    const LayerRenderPlan layer_plan = svg_internal::LayerPlanFor(db);
    auto [render_entities, shapes] = BuildRenderList(
        entities, db.BlockHeaders(), out, filter != nullptr ? &filter->layers : nullptr,
        filter != nullptr ? &filter->colors : nullptr,
        filter != nullptr ? &filter->hidden_layers : nullptr, dark, owner_roots,
        owner_roots_exclude, &layer_plan, true,
        filter != nullptr ? &filter->hidden_handles : nullptr,
        filter != nullptr ? &filter->draw_order : nullptr);
    SampleZeroWidthBulgePolylines(render_entities, shapes);

    constexpr int kMaxCanvas = 8192;
    const bool w_ok = (width == 0 || (width > 0 && width <= kMaxCanvas)) && out_rgb != nullptr;
    const bool h_ok = height == 0 || (height > 0 && height <= kMaxCanvas);
    if (!w_ok || !h_ok) return false;
    const int w = width > 0 ? width : 900;
    const int h = height > 0 ? height : 900;

    Box3 box;
    if (world_box != nullptr && world_box->valid && world_box->Width() > 0.0 &&
        world_box->Height() > 0.0) {
        box.Add(dwg::core::Vec3{world_box->min_x, world_box->min_y, 0.0});
        box.Add(dwg::core::Vec3{world_box->max_x, world_box->max_y, 0.0});
    }
    if (!box.IsValid()) {

        const Box3 acad = svg_internal::AcadModelExtents(db);
        box = FrameBoxOf(render_entities, shapes, &out.blue_frame_used, &acad);
        AnchorDegenerateBox(box);
        if (box.IsValid() && box.Width() > 0.0 && box.Height() > 0.0) {

            const Bounds raw{true, box.MinX(), box.MinY(), 0.0, box.MaxX(), box.MaxY(), 0.0};
            const Bounds fitted = FitBoundsToCanvas(raw, w, h);
            Box3 framed;
            framed.Add(dwg::core::Vec3{fitted.min_x, fitted.min_y, 0.0});
            framed.Add(dwg::core::Vec3{fitted.max_x, fitted.max_y, 0.0});
            if (framed.IsValid()) box = framed;
        }
    }

    dwg::rendering::Viewport vp;
    vp.world_bounds = box;
    vp.output_width = static_cast<double>(w);
    vp.output_height = static_cast<double>(h);
    vp.scale = 0.0;

    const double scale = dwg::rendering::ViewTransform::From(vp).Scale();

    const bool sized_point_marker = !std::isnan(point_size);
    const double marker_radius_override =
        sized_point_marker ? PointMarkerRadiusWorld(point_size, box.IsValid() ? box.Height() : 0.0)
                           : std::numeric_limits<double>::quiet_NaN();

    dwg::rendering::RenderOptions options;
    options.dark = dark;
    options.point_mode = pdmode;

    options.lineweight_display = show_lineweight;
    auto dev = dwg::rendering::CreateRasterDevice(w, h, options);
    dev->BeginPass(vp);
    ProjectAll(render_entities, shapes, *dev, out, scale, dark, pdmode, marker_radius_override);
    dev->EndPass();

    out.elements = dev->ElementCount();
    out.scale = scale;
    out.margin = 0.0;
    *out_rgb = dev->Rgb();
    return true;
}

}

bool WritePngFile(const Database& db, const std::string& path, int width, int height,
                  SvgRenderStats* stats, bool dark, bool show_lineweight) {
    std::vector<std::uint8_t> rgb;

    if (!RenderRgbCore(db, width, height, nullptr, nullptr, stats, &rgb, dark, db.PointMode(),
                       show_lineweight, db.PointSize())) return false;
    return dwg::rendering::WritePngRgbFile(path, width > 0 ? width : 900,
                                           height > 0 ? height : 900, rgb);
}

bool WritePngLayeredFile(const Database& db, const std::string& path,
                         const PngLayerFilter& filter, int width, int height,
                         SvgRenderStats* stats, bool dark) {
    std::vector<std::uint8_t> rgb;
    if (!RenderRgbCore(db, width, height, nullptr, &filter, stats, &rgb, dark, db.PointMode(),
                       true, db.PointSize())) return false;
    return dwg::rendering::WritePngRgbFile(path, width > 0 ? width : 900,
                                           height > 0 ? height : 900, rgb);
}

bool WritePngFileEx(const Database& db, const std::string& path, int width, int height,
                    const Bounds& world_box, const PngLayerFilter* filter,
                    SvgRenderStats* stats, bool dark, bool show_lineweight) {
    std::vector<std::uint8_t> rgb;
    if (!RenderRgbCore(db, width, height, &world_box, filter, stats, &rgb, dark, db.PointMode(),
                       show_lineweight, db.PointSize())) return false;
    return dwg::rendering::WritePngRgbFile(path, width, height, rgb);
}

bool WritePngFileExMfc(const Database& db, const std::string& path, int width, int height,
                       const Bounds& world_box, const PngLayerFilter* filter,
                       SvgRenderStats* stats, bool dark, bool show_lineweight, int point_mode,
                       double point_size) {
    std::vector<std::uint8_t> rgb;
    const int pdmode = point_mode >= 0 ? point_mode : db.PointMode();
    const double pdsize = std::isnan(point_size) ? db.PointSize() : point_size;
    if (!RenderRgbCore(db, width, height, &world_box, filter, stats, &rgb, dark, pdmode,
                       show_lineweight, pdsize)) return false;
    return dwg::rendering::WritePngRgbFile(path, width, height, rgb);
}

bool RenderPngRgb(const Database& db, int width, int height, const Bounds& world_box,
                  const PngLayerFilter* filter, std::vector<std::uint8_t>* out_rgb,
                  SvgRenderStats* stats, bool dark, bool show_lineweight, int point_mode,
                  double point_size) {
const int pdmode = point_mode >= 0 ? point_mode : db.PointMode();
    const double pdsize = std::isnan(point_size) ? db.PointSize() : point_size;
    return RenderRgbCore(db, width, height, &world_box, filter, stats, out_rgb, dark, pdmode,
                         show_lineweight, pdsize);
}

std::string RenderPdfLayoutPageCore(const svg_internal::LayoutPagePlan& plan,
                                    SvgRenderStats& out, bool dark, int pdmode);
bool RenderPngLayoutPageCore(const svg_internal::LayoutPagePlan& plan,
                             SvgRenderStats& out, int w, int h, bool dark, int pdmode,
                             std::vector<std::uint8_t>& out_rgb);

std::string RenderPdfLayoutPage(std::span<const EntityInfo> entities,
                                std::span<const BlockHeaderInfo> blocks,
                                SvgRenderStats* stats, bool dark) {
    SvgRenderStats local;
    SvgRenderStats& out = stats != nullptr ? *stats : local;
    auto plan = svg_internal::PlanLayoutPage(entities, blocks, out, nullptr, nullptr, nullptr,
                                             nullptr);
    if (!plan) return {};
    return RenderPdfLayoutPageCore(*plan, out, dark, 0);
}

std::string RenderPdfLayoutPage(const Database& db, SvgRenderStats* stats, bool dark,
                                const PngLayerFilter* filter) {
    SvgRenderStats local;
    SvgRenderStats& out = stats != nullptr ? *stats : local;
    const std::vector<std::string>* only_layers = filter ? &filter->layers : nullptr;
    const std::vector<int>* only_colors = filter ? &filter->colors : nullptr;
    const std::vector<std::string>* hidden_layers = filter ? &filter->hidden_layers : nullptr;

    const LayerRenderPlan layer_plan = svg_internal::LayerPlanFor(db);
    auto plan = svg_internal::PlanLayoutPage(db.Entities(), db.BlockHeaders(), out,
                                             only_layers, only_colors, hidden_layers, nullptr,
                                             &layer_plan);
    if (!plan) {
        return BuildPdfString(db, out, only_layers, only_colors, dark, db.PointMode(),
                              nullptr, false, db.PointSize());
    }

    return RenderPdfLayoutPageCore(*plan, out, dark, db.PointMode());
}

std::string RenderPdfLayoutPageCore(const svg_internal::LayoutPagePlan& plan,
                                    SvgRenderStats& out, bool dark, int pdmode) {
    Box3 box = plan.frame_box;
    double pdf_scale = kScale;
    double content_w = kScale;
    double content_h = kScale;
    if (box.IsValid()) {
        content_w = box.Width();
        content_h = box.Height();
        if (content_w > 0.0 && content_h > 0.0)
            pdf_scale = std::min(kScale / content_w, kScale / content_h);
        const double d = kMargin / pdf_scale;
        box.Add(dwg::core::Vec3{box.MinX() - d, box.MinY() - d, 0.0});
        box.Add(dwg::core::Vec3{box.MaxX() + d, box.MaxY() + d, 0.0});
    }
    dwg::rendering::Viewport vp;
    vp.world_bounds = box;
    vp.output_width = content_w * pdf_scale + 2.0 * kMargin;
    vp.output_height = content_h * pdf_scale + 2.0 * kMargin;
    vp.scale = pdf_scale;

    dwg::rendering::RenderOptions options;
    options.dark = dark;
    options.point_mode = pdmode;
    auto dev = dwg::rendering::CreatePdfDevice(options);
    dev->BeginPass(vp);
    svg_internal::EmitLayoutPage(*dev, plan, out, pdf_scale, dark, pdmode);
    dev->EndPass();

    out.elements = dev->ElementCount();
    out.scale = pdf_scale;
    out.margin = kMargin;
    return dev->Result();
}

bool RenderPngLayoutPage(std::span<const EntityInfo> entities,
                         std::span<const BlockHeaderInfo> blocks, int width, int height,
                         std::vector<std::uint8_t>* out_rgb, SvgRenderStats* stats,
                         bool dark) {
    SvgRenderStats local;
    SvgRenderStats& out = stats != nullptr ? *stats : local;
    constexpr int kMaxCanvas = 8192;
    const bool w_ok = (width == 0 || (width > 0 && width <= kMaxCanvas)) && out_rgb != nullptr;
    const bool h_ok = height == 0 || (height > 0 && height <= kMaxCanvas);
    if (!w_ok || !h_ok) return false;
    const int w = width > 0 ? width : 900;
    const int h = height > 0 ? height : 900;

    auto plan = svg_internal::PlanLayoutPage(entities, blocks, out, nullptr, nullptr, nullptr,
                                             nullptr);
    if (!plan) return false;
    return RenderPngLayoutPageCore(*plan, out, w, h, dark, 0, *out_rgb);
}

bool RenderPngLayoutPage(const Database& db, int width, int height,
                         std::vector<std::uint8_t>* out_rgb, SvgRenderStats* stats,
                         bool dark, const PngLayerFilter* filter) {
    SvgRenderStats local;
    SvgRenderStats& out = stats != nullptr ? *stats : local;
    constexpr int kMaxCanvas = 8192;
    const bool w_ok = (width == 0 || (width > 0 && width <= kMaxCanvas)) && out_rgb != nullptr;
    const bool h_ok = height == 0 || (height > 0 && height <= kMaxCanvas);
    if (!w_ok || !h_ok) return false;
    const int w = width > 0 ? width : 900;
    const int h = height > 0 ? height : 900;

    const std::vector<std::string>* only_layers = filter ? &filter->layers : nullptr;
    const std::vector<int>* only_colors = filter ? &filter->colors : nullptr;
    const std::vector<std::string>* hidden_layers = filter ? &filter->hidden_layers : nullptr;

    const LayerRenderPlan layer_plan = svg_internal::LayerPlanFor(db);
    auto plan = svg_internal::PlanLayoutPage(db.Entities(), db.BlockHeaders(), out,
                                             only_layers, only_colors, hidden_layers, nullptr,
                                             &layer_plan);
    if (!plan) {
        return RenderRgbCore(db, w, h, nullptr, filter, stats, out_rgb, dark,
                             db.PointMode(), true, db.PointSize());
    }

    return RenderPngLayoutPageCore(*plan, out, w, h, dark, db.PointMode(), *out_rgb);
}

bool RenderPngLayoutPageCore(const svg_internal::LayoutPagePlan& plan, SvgRenderStats& out,
                             int w, int h, bool dark, int pdmode,
                             std::vector<std::uint8_t>& out_rgb) {
    Box3 box = plan.frame_box;
    if (box.IsValid()) {
        const double mx = std::max(box.Width() * 0.02, 1e-9);
        const double my = std::max(box.Height() * 0.02, 1e-9);
        box.Add(dwg::core::Vec3{box.MinX() - mx, box.MinY() - my, 0.0});
        box.Add(dwg::core::Vec3{box.MaxX() + mx, box.MaxY() + my, 0.0});
    }
    dwg::rendering::Viewport vp;
    vp.world_bounds = box;
    vp.output_width = static_cast<double>(w);
    vp.output_height = static_cast<double>(h);
    vp.scale = 0.0;
    const double scale = dwg::rendering::ViewTransform::From(vp).Scale();

    dwg::rendering::RenderOptions options;
    options.dark = dark;
    options.point_mode = pdmode;
    auto dev = dwg::rendering::CreateRasterDevice(w, h, options);
    dev->BeginPass(vp);
    svg_internal::EmitLayoutPage(*dev, plan, out, scale, dark, pdmode);
    dev->EndPass();

    out.elements = dev->ElementCount();
    out.scale = scale;
    out.margin = 0.0;
    out_rgb = dev->Rgb();
    return true;
}

bool WritePngLayoutPageFile(const Database& db, const std::string& path, int width,
                            int height, SvgRenderStats* stats, bool dark,
                            const PngLayerFilter* filter) {
    std::vector<std::uint8_t> rgb;
    if (!RenderPngLayoutPage(db, width, height, &rgb, stats, dark, filter)) return false;
    const int w = width > 0 ? width : 900;
    const int h = height > 0 ? height : 900;
    return dwg::rendering::WritePngRgbFile(path, w, h, rgb);
}

bool WritePdfLayoutPageFile(const Database& db, const std::string& path,
                            SvgRenderStats* stats, bool dark,
                            const PngLayerFilter* filter) {
    return WriteTextAtomically(path, RenderPdfLayoutPage(db, stats, dark, filter));
}

}
