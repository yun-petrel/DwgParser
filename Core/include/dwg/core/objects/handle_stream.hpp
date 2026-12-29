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
#include "dwg/core/objects/reader/entity_reader.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

struct EntityHandleStreamCapture {

    CommonEntityData common;

    io::HandleReference owner;
    std::vector<io::HandleReference> reactors;
    bool has_xdic = false;
    io::HandleReference xdic;
    bool has_links = false;
    io::HandleReference prev;
    io::HandleReference next;
    io::HandleReference layer;
    bool has_ltype = false;
    io::HandleReference ltype;
    bool has_material = false;
    io::HandleReference material;
    bool has_shadow = false;
    io::HandleReference shadow;
    bool has_plotstyle = false;
    io::HandleReference plotstyle;
    bool has_vs_full = false;
    io::HandleReference vs_full;
    bool has_vs_face = false;
    io::HandleReference vs_face;
    bool has_vs_edge = false;
    io::HandleReference vs_edge;

    std::int64_t common_end_bit = 0;
    std::int64_t tail_end_bit = 0;
};

struct HandleStreamLoss {
    bool prev_next_dropped = false;
    bool material_dropped = false;
    bool visual_style_dropped = false;

    bool tail_carried = false;
};

[[nodiscard]] bool TryParseEntityHandleStream(std::span<const std::uint8_t> data,
                                              std::int64_t hs_start, DwgVersion src_version,
                                              const CommonEntityData& common,
                                              std::int64_t tail_end_bit,
                                              EntityHandleStreamCapture* out, std::string* why);

void WriteEntityHandleStream(io::BitWriter& w, std::span<const std::uint8_t> source,
                             const EntityHandleStreamCapture& cap, DwgVersion src_version,
                             const format::TargetShape& dst, HandleStreamLoss* loss = nullptr);

}
