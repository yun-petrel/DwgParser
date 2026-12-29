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

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "dwg/rendering/pixel_buffer.hpp"

namespace dwg::rendering {

[[nodiscard]] std::vector<std::uint8_t> EncodePngRgb(int width, int height,
                                                    const std::vector<std::uint8_t>& rgb);

[[nodiscard]] std::vector<std::uint8_t> EncodePng(const PixelBuffer& buffer);

bool WritePngRgbFile(const std::string& path, int width, int height,
                     const std::vector<std::uint8_t>& rgb);

[[nodiscard]] bool WritePngBytes(std::span<const std::uint8_t> bytes, const std::string& path);

[[nodiscard]] bool WritePngFile(const PixelBuffer& buffer, const std::string& path);

}
