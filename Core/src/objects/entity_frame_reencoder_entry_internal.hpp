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
#include <map>
#include <optional>
#include <span>
#include <vector>

#include "dwg/core/objects/entity_frame_reencoder.hpp"

namespace dwg::core::objects::detail {

[[nodiscard]] std::optional<ReencodedFrame> ReencodeEntityFrameImpl(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    DwgVersion dst_version, Diagnostics& diags, const GeometryEditMap* edits,
    const format::ClassTable* classes, bool allow_resize, const format::TargetShape* dst,
    std::uint16_t legacy_codepage,
    const std::map<std::uint64_t, std::vector<std::uint8_t>>* acis_payloads,
    const EntityChainStampMap* chain_stamps, const ViewportVxStampMap* vx_stamps);

}
