// DwgParser - Copyright (C) 2026 yun-petrel
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as published
// by the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.
//
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dwg/api/block_expand.hpp"
#include "dwg/api/svg_export.hpp"
#include "dwg/core/model/geometry.hpp"
#include "dwg/rendering/draw_device.hpp"
#include "dwg/rendering/pdf_device.hpp"
#include "dwg/rendering/raster_device.hpp"
#include "dwg/rendering/svg_device.hpp"
#include "svg_projection_helpers.hpp"
#include "utf8_path.hpp"

namespace dwg::api::svg_internal {

inline constexpr double kScale = 1000.0;
inline constexpr double kMargin = 10.0;

using Vec2 = dwg::core::Vec2;
using Box3 = dwg::core::Box3;
using SvgDevice = dwg::rendering::SvgDevice;
using DrawDevice = dwg::rendering::DrawDevice;
using RasterDevice = dwg::rendering::RasterDevice;
using Stroke = dwg::rendering::StrokeStyle;
using Fill = dwg::rendering::FillStyle;

inline constexpr double kMarkerDiameterOut = 10.0;

inline Vec2 ToVec2(const Point& p) noexcept { return Vec2{p.x, p.y}; }

double MarkerRadiusWorld(double scale) noexcept;

double PointMarkerRadiusWorld(double pdsize, double viewport_height_world) noexcept;

std::vector<std::vector<Vec2>> ShapeStrokesOf(const EntityInfo& e);

bool Project(const EntityInfo& e, SvgShape shape, DrawDevice& dev, Stroke stroke,
             double marker_radius = kMarkerDiameterOut * 0.5 / kScale, bool dark = false,
             int pdmode = 0, bool sized_point_marker = false);

void Accumulate(const EntityInfo& e, SvgShape shape, Box3& box, FramePoints* pts);

bool SampleFitSplinePoints(const EntityInfo& e, std::vector<Vec2>* out);

void AnchorDegenerateBox(Box3& box);

Box3 FrameBoxOf(std::span<const EntityInfo> entities, std::span<const SvgShape> shapes,
                bool* blue_used = nullptr, const Box3* acad_extents = nullptr);

Box3 AcadModelExtents(const Database& db);

void ProjectAll(std::span<const EntityInfo> entities, std::span<const SvgShape> shapes,
                DrawDevice& dev, SvgRenderStats& out, double scale, bool dark = false,
                int pdmode = 0,
                double marker_radius_override = std::numeric_limits<double>::quiet_NaN());

using path_io::Utf8Path;

bool WriteTextAtomically(const std::string& path, std::string_view content);

std::string HexCode(std::int16_t code);

void DecomposeOwnerFilter(const PngLayerFilter* filter,
                          const std::vector<std::uint64_t>** owner_roots,
                          bool* owner_roots_exclude);

std::pair<std::vector<EntityInfo>, std::vector<SvgShape>> BuildRenderList(
    std::span<const EntityInfo> entities, std::span<const BlockHeaderInfo> blocks,
    SvgRenderStats& out, const std::vector<std::string>* only_layers,
    const std::vector<int>* only_colors, const std::vector<std::string>* hidden_layers,
    bool dark = false, const std::vector<std::uint64_t>* owner_roots = nullptr,
    bool owner_roots_exclude = false, const LayerRenderPlan* layer_plan = nullptr,
    bool exclude_paper_space = false,
    const std::vector<std::uint64_t>* hidden_handles = nullptr,
    const std::vector<std::uint64_t>* draw_order = nullptr);

inline void SampleZeroWidthBulgePolylines(std::vector<EntityInfo>& entities,
                                          std::vector<SvgShape>& shapes) {
    constexpr double kPi = 3.14159265358979323846;
    const std::size_t count = std::min(entities.size(), shapes.size());
    for (std::size_t idx = 0; idx < count; ++idx) {
        if (shapes[idx] != SvgShape::kPolyline) continue;
        EntityInfo& e = entities[idx];

        if (e.type != "LwPolyline" && e.type != "Polyline2D") continue;
        const std::size_t n = e.vertices.size();
        if (n < 2 || e.bulges.size() != n) continue;

        bool has_width = false;
        if (e.vertex_start_widths.size() == n && e.vertex_end_widths.size() == n) {
            for (std::size_t i = 0; i < n && !has_width; ++i) {
                const double sw = e.vertex_start_widths[i];
                const double ew = e.vertex_end_widths[i];
                if ((std::isfinite(sw) && sw > 0.0) || (std::isfinite(ew) && ew > 0.0))
                    has_width = true;
            }
        } else if (std::isfinite(e.constant_width) && e.constant_width > 0.0) {
            has_width = true;
        }
        if (has_width) continue;

        bool has_bulge = false;
        for (std::size_t i = 0; i < n && !has_bulge; ++i)
            if (std::isfinite(e.bulges[i]) && std::fabs(e.bulges[i]) > 1e-12) has_bulge = true;
        if (!has_bulge) continue;

        std::vector<Point> sampled;
        sampled.reserve(n * 8);
        const auto append = [&sampled](const Point& p) {
            if (!sampled.empty()) {
                const double dx = p.x - sampled.back().x;
                const double dy = p.y - sampled.back().y;
                if (dx * dx + dy * dy <= 1e-18) return;
            }
            sampled.push_back(p);
        };
        append(e.vertices[0]);
        const std::size_t segs = e.closed ? n : n - 1;
        for (std::size_t i = 0; i < segs; ++i) {
            const Point& a = e.vertices[i];
            const Point& b = e.vertices[(i + 1) % n];
            const double bulge = e.bulges[i];
            const double dx = b.x - a.x, dy = b.y - a.y;
            const double d = std::hypot(dx, dy);
            const double theta = 4.0 * std::atan(bulge);
            if (!std::isfinite(bulge) || std::fabs(bulge) <= 1e-12 || !(d > 1e-12) ||
                !std::isfinite(theta) || std::fabs(theta) >= 2.0 * kPi) {
                append(b);
                continue;
            }
            const double half = theta * 0.5;
            const double sin_half = std::sin(half);
            const double tan_half = std::tan(half);
            if (std::fabs(sin_half) <= 1e-12 || std::fabs(tan_half) <= 1e-12) {
                append(b);
                continue;
            }
            const double radius = d / (2.0 * std::fabs(sin_half));
            const double offset = d / (2.0 * tan_half);
            const double nx = -dy / d, ny = dx / d;
            const double cx = (a.x + b.x) * 0.5 + nx * offset;
            const double cy = (a.y + b.y) * 0.5 + ny * offset;
            const double a0 = std::atan2(a.y - cy, a.x - cx);
            const int steps = std::clamp(
                static_cast<int>(std::ceil(std::fabs(theta) / (kPi / 32.0))), 8, 256);
            for (int k = 1; k <= steps; ++k) {
                const double t = static_cast<double>(k) / static_cast<double>(steps);
                const double ang = a0 + theta * t;
                Point p{cx + radius * std::cos(ang), cy + radius * std::sin(ang), a.z};
                append(p);
            }
        }
        if (sampled.size() < 2) continue;
        e.vertices = std::move(sampled);
        e.bulges.clear();
        e.vertex_start_widths.clear();
        e.vertex_end_widths.clear();
        e.constant_width = 0.0;
    }
}

void RenderListToDevice(
    std::span<const EntityInfo> entities, std::span<const BlockHeaderInfo> blocks,
    DrawDevice& device, SvgRenderStats& out, const std::vector<std::string>* only_layers,
    const std::vector<int>* only_colors, const std::vector<std::string>* hidden_layers,
    bool dark, int pdmode, const std::vector<std::uint64_t>* owner_roots,
    bool owner_roots_exclude, const LayerRenderPlan* layer_plan = nullptr,
    const Box3* acad_extents = nullptr,
    const std::vector<std::uint64_t>* hidden_handles = nullptr,
    const std::vector<std::uint64_t>* draw_order = nullptr,
    double point_size = std::numeric_limits<double>::quiet_NaN());

std::string RenderSvgFromEntitiesImpl(
    std::span<const EntityInfo> entities, std::span<const BlockHeaderInfo> blocks,
    SvgRenderStats* stats, const std::vector<std::string>* only_layers,
    const std::vector<int>* only_colors, const std::vector<std::string>* hidden_layers,
    bool dark, int pdmode,
    const std::vector<std::uint64_t>* owner_roots, bool owner_roots_exclude,
    const LayerRenderPlan* layer_plan = nullptr, const Box3* acad_extents = nullptr,
    const std::vector<std::uint64_t>* hidden_handles = nullptr,
    const std::vector<std::uint64_t>* draw_order = nullptr,
    double point_size = std::numeric_limits<double>::quiet_NaN());

std::string RenderSvgLayoutPageImpl(
    std::span<const EntityInfo> entities, std::span<const BlockHeaderInfo> blocks,
    SvgRenderStats* stats, const std::vector<std::string>* only_layers,
    const std::vector<int>* only_colors, const std::vector<std::string>* hidden_layers,
    bool dark, int pdmode,
    const std::vector<std::uint64_t>* paper_roots,
    const LayerRenderPlan* layer_plan = nullptr);

struct LayoutPagePlan {
    std::vector<EntityInfo> paper;
    std::vector<SvgShape> paper_shapes;
    std::vector<EntityInfo> model;
    std::vector<SvgShape> model_shapes;
    struct View {
        Vec2 lo;
        Vec2 hi;
        std::vector<EntityInfo> model_xformed;
        std::vector<SvgShape> model_shapes;
    };
    std::vector<View> views;
    Box3 frame_box;
};
[[nodiscard]] std::optional<LayoutPagePlan> PlanLayoutPage(
    std::span<const EntityInfo> entities, std::span<const BlockHeaderInfo> blocks,
    SvgRenderStats& out, const std::vector<std::string>* only_layers,
    const std::vector<int>* only_colors, const std::vector<std::string>* hidden_layers,
    const std::vector<std::uint64_t>* paper_roots,
    const LayerRenderPlan* layer_plan = nullptr);

[[nodiscard]] LayerRenderPlan LayerPlanFor(const Database& db);

void EmitLayoutPage(DrawDevice& dev, const LayoutPagePlan& plan, SvgRenderStats& out,
                    double scale, bool dark, int pdmode);
}
