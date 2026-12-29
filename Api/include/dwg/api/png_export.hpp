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
