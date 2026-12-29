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

#include "dwg/core/format/target_shape.hpp"
#include "dwg/core/objects/entity_common_section.hpp"
#include "dwg/core/objects/entity_frame_reencoder.hpp"

namespace dwg::core::objects {

std::optional<ReencodedFrame> ReencodeCrossVersionFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion src_version,
    const format::TargetShape& dst, const EntityCommonSection& sec, std::int16_t type_code,
    std::int64_t hs, std::uint64_t frame_end, const GeometryEditMap* edits, Diagnostics& diags);

}
