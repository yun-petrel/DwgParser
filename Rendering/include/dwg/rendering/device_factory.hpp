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

#include <memory>

#include "dwg/rendering/pdf_device.hpp"
#include "dwg/rendering/raster_device.hpp"
#include "dwg/rendering/svg_device.hpp"

namespace dwg::rendering {

struct RenderOptions {
    bool dark = false;
    bool lineweight_display = true;
    int point_mode = 0;
    bool pdf_compress = true;
};

[[nodiscard]] std::unique_ptr<SvgDevice> CreateSvgDevice(const RenderOptions& options = {});
[[nodiscard]] std::unique_ptr<PdfDevice> CreatePdfDevice(const RenderOptions& options = {});
[[nodiscard]] std::unique_ptr<RasterDevice> CreateRasterDevice(
    int width, int height, const RenderOptions& options = {});

}
