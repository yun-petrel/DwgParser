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
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/version.hpp"

namespace dwg::core::objects {

inline constexpr std::int16_t kProxyEntityTypeCode = 498;
inline constexpr std::int16_t kProxyObjectTypeCode = 499;

[[nodiscard]] std::optional<std::vector<std::uint8_t>> BuildMinimalProxyFrame(
    std::span<const std::uint8_t> source_frame, DwgVersion source, DwgVersion target,
    std::int16_t proxy_type, std::int16_t class_id, std::uint32_t proxy_version,
    std::span<const std::uint8_t> proxy_graphics, std::span<const std::uint8_t> proxy_data,
    std::int64_t proxy_data_bits, std::string* why);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> RebuildFrameWithoutPreview(
    std::span<const std::uint8_t> frame, DwgVersion version, std::string* why);

}
