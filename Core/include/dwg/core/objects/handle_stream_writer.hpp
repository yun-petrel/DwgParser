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

#include "dwg/core/format/target_shape.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

struct EntityCommonSection;
struct CommonEntityData;

struct EntityHandleStream {
    io::HandleReference owner;
    std::vector<io::HandleReference> reactors;
    io::HandleReference xdic;
    bool has_xdic_slot = false;
    io::HandleReference prev;
    io::HandleReference next;
    bool has_links_slots = false;
    io::HandleReference layer;
    io::HandleReference ltype;
    bool has_ltype_slot = false;
    io::HandleReference material;
    bool has_material_slot = false;
    io::HandleReference shadow;
    bool has_shadow_slot = false;
    io::HandleReference plotstyle;
    bool has_plotstyle_slot = false;
    io::HandleReference full_visual_style;
    bool has_full_visual_style_slot = false;
    io::HandleReference face_visual_style;
    bool has_face_visual_style_slot = false;
    io::HandleReference edge_visual_style;
    bool has_edge_visual_style_slot = false;
    std::vector<io::HandleReference> type_axis;
    std::int64_t start_bit = 0;
    std::int64_t end_bit = 0;
    std::int64_t pad_bits = 0;
};

[[nodiscard]] bool TryParseEntityHandleStream(std::span<const std::uint8_t> data,
                                               std::size_t ms_start,
                                               const EntityCommonSection& sec,
                                               DwgVersion src_version,
                                               EntityHandleStream* out,
                                               std::string* reject_reason);

[[nodiscard]] bool TryWriteEntityHandleStream(io::BitWriter& w,
                                               const EntityHandleStream& stream,
                                               const CommonEntityData& common,
                                               DwgVersion src_version,
                                               std::int16_t type_code,
                                               const format::TargetShape& dst,
                                               std::string* reject_reason,
                                               bool type_axis_prepared = false);

}
