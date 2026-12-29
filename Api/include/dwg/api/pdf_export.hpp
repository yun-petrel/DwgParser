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

#include <string>

#include "dwg/api/database.hpp"
#include "dwg/api/svg_export.hpp"

namespace dwg::api {

bool WritePdfFile(const Database& db, const std::string& path, SvgRenderStats* stats,
                  bool dark = false);

[[nodiscard]] std::string RenderPdfLayoutPage(const Database& db,
                                              SvgRenderStats* stats = nullptr,
                                              bool dark = false,
                                              const PngLayerFilter* filter = nullptr);

[[nodiscard]] std::string RenderPdfLayoutPage(std::span<const EntityInfo> entities,
                                              std::span<const BlockHeaderInfo> blocks,
                                              SvgRenderStats* stats = nullptr,
                                              bool dark = false);

bool WritePdfLayoutPageFile(const Database& db, const std::string& path,
                            SvgRenderStats* stats = nullptr, bool dark = false,
                            const PngLayerFilter* filter = nullptr);
bool WritePdfLayeredFile(const Database& db, const std::string& path,
                         const PngLayerFilter& filter, SvgRenderStats* stats,
                         bool dark = false);

}
