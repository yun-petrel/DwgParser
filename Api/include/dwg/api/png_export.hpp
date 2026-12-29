#pragma once

#include <cstddef>
#include <limits>
#include <string>
#include <vector>

#include "dwg/api/database.hpp"
#include "dwg/api/svg_export.hpp"

namespace dwg::api {

[[nodiscard]] Bounds FitBoundsToCanvas(const Bounds& box, int width, int height);

bool WritePngFile(const Database& db, const std::string& path, int width = 0, int height = 0,
                  SvgRenderStats* stats = nullptr, bool dark = false,
                  bool show_lineweight = true);

bool WritePngLayeredFile(const Database& db, const std::string& path,
                         const PngLayerFilter& filter, int width = 0, int height = 0,
                         SvgRenderStats* stats = nullptr, bool dark = false);

bool WritePngFileEx(const Database& db, const std::string& path, int width, int height,
                    const Bounds& world_box, const PngLayerFilter* filter = nullptr,
                    SvgRenderStats* stats = nullptr, bool dark = false,
                    bool show_lineweight = true);

bool WritePngFileExMfc(const Database& db, const std::string& path, int width, int height,
                       const Bounds& world_box, const PngLayerFilter* filter = nullptr,
                       SvgRenderStats* stats = nullptr, bool dark = false,
                       bool show_lineweight = true, int point_mode = -1,
                       double point_size = std::numeric_limits<double>::quiet_NaN());

bool RenderPngRgb(const Database& db, int width, int height, const Bounds& world_box,
                  const PngLayerFilter* filter, std::vector<std::uint8_t>* out_rgb,
                  SvgRenderStats* stats = nullptr, bool dark = false,
                  bool show_lineweight = true, int point_mode = -1,
                  double point_size = std::numeric_limits<double>::quiet_NaN());

bool RenderPngLayoutPage(const Database& db, int width, int height,
                         std::vector<std::uint8_t>* out_rgb,
                         SvgRenderStats* stats = nullptr, bool dark = false,
                         const PngLayerFilter* filter = nullptr);

bool RenderPngLayoutPage(std::span<const EntityInfo> entities,
                         std::span<const BlockHeaderInfo> blocks, int width, int height,
                         std::vector<std::uint8_t>* out_rgb,
                         SvgRenderStats* stats = nullptr, bool dark = false);

bool WritePngLayoutPageFile(const Database& db, const std::string& path, int width = 0,
                            int height = 0, SvgRenderStats* stats = nullptr,
                            bool dark = false, const PngLayerFilter* filter = nullptr);

}
