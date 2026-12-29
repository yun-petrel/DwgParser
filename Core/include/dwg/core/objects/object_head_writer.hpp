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

#include "dwg/core/format/target_shape.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

struct ObjectHead {
    io::HandleReference own;
    std::int32_t num_reactors = 0;
    bool is_xdic_missing = false;
    bool has_ds_data = false;
    std::int64_t eed_start_bit = 0;
    std::int64_t eed_end_bit = 0;
    std::int64_t body_start_bit = 0;
};

[[nodiscard]] bool TryParseObjectHead(std::span<const std::uint8_t> data, std::int64_t start_bit,
                                      DwgVersion version, ObjectHead* out, std::string* why);

void WriteObjectHead(io::BitWriter& w, std::span<const std::uint8_t> source,
                     const ObjectHead& head, DwgVersion src_version,
                     const format::TargetShape& dst);

}
