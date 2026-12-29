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
#include "dwg/core/objects/reader/entity_reader.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

struct EntityCommonSection {
    std::int64_t section_start_bit = 0;
    io::HandleReference own;
    std::int64_t eed_start_bit = 0;
    std::int64_t eed_end_bit = 0;
    std::int64_t preview_start_bit = 0;
    std::int64_t preview_end_bit = 0;
    std::int64_t color_start_bit = 0;
    std::int64_t color_end_bit = 0;
    CommonEntityData common;
    bool has_ds_data = false;

    std::int64_t xdic_missing_bit = -1;
    std::int16_t r2000_color_raw = 256;
    std::int64_t common_end_bit = 0;

    std::uint32_t ms_consumed = 0;
    std::uint32_t ms_size = 0;
    std::uint32_t bitsize = 0;
    std::uint32_t r2010_umc_len = 0;
};

[[nodiscard]] bool TryParseEntityCommonSection(std::span<const std::uint8_t> data,
                                               std::size_t ms_start, DwgVersion version,
                                               EntityCommonSection* out,
                                               std::string* reject_reason);

struct CommonSectionLoss {

    bool true_color_dropped = false;

    bool material_dropped = false;

    bool visual_style_dropped = false;
};

void WriteEntityCommonSection(io::BitWriter& w, std::span<const std::uint8_t> source,
                              const EntityCommonSection& sec, DwgVersion src_version,
                              const format::TargetShape& dst,
                              CommonSectionLoss* loss = nullptr);

void WriteEntityCommonSection(io::BitWriter& w, std::span<const std::uint8_t> source,
                              const EntityCommonSection& sec, DwgVersion version);

[[nodiscard]] std::int64_t EntityHandleStreamStartBit(std::span<const std::uint8_t> data,
                                                      std::size_t ms_start,
                                                      const EntityCommonSection& sec,
                                                      DwgVersion version);

}
