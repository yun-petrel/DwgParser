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
#include <span>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/entity_frame_reencoder.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

using AcisPayloadMap = std::map<std::uint64_t, std::vector<std::uint8_t>>;

GeometryEditStatus ApplyModelerGeometryEdit(const GeometryEditMap* edits,
                                            std::uint64_t own_handle,
                                            std::int16_t type_code, io::BitReader& gr,
                                            std::int64_t hs, std::int64_t geom_end,
                                            const std::span<const std::uint8_t> data,
                                            io::BitWriter& w, Diagnostics& diags,
                                            bool* edited);

enum class AcisInlineBackfillStatus : std::uint8_t {
    kNotApplicable = 0,
    kWritten,
    kRejected,
};

AcisInlineBackfillStatus TryWriteAcisInlineBackfill(
    const std::span<const std::uint8_t> data, std::uint64_t own_handle,
    std::int16_t type_code, DwgVersion source_version, DwgVersion target_version,
    io::BitReader& gr, std::int64_t hs, const std::span<const std::uint8_t> payload,
    io::BitWriter& w, Diagnostics& diags);

[[nodiscard]] bool ReencodeModelerGeometryCase(
    const AcisPayloadMap* payloads, const std::span<const std::uint8_t> data,
    std::uint64_t own_handle, std::int16_t type_code, DwgVersion source_version,
    DwgVersion target_version, io::BitReader& gr, std::int64_t hs,
    const GeometryEditMap* edits, io::BitWriter& w, Diagnostics& diags,
    bool* geometry_reencoded, bool* edited);

}
