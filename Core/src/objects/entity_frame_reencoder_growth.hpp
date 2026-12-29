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
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/entity_common_section.hpp"

namespace dwg::core::objects {

void WriteVersionDeltaCommonSection(io::BitWriter& bw, std::span<const std::uint8_t> data,
                                    const EntityCommonSection& sec, DwgVersion source,
                                    DwgVersion target, std::int64_t hs,
                                    CommonSectionLoss* loss);

[[nodiscard]] bool FinishFrameWithHandleStreamGrowth(
    io::BitWriter& w, std::int64_t frame_base, std::int64_t crc_bit,
    std::size_t ms_consumed, std::size_t umc_len, bool source_r2010,
    std::uint64_t own_handle, std::int16_t type_code, Diagnostics& diags,
    std::vector<std::uint8_t>* bytes, bool* resized);

[[nodiscard]] std::vector<std::uint8_t> AssembleCrossFamilyFrame(
    io::BitWriter& body, std::size_t ms_consumed, bool dst_r2010,
    std::int64_t local_handle_stream_bit, bool pad_one = false);

[[nodiscard]] bool FinishVariableLengthSameFamilyFrame(
    io::BitWriter& w, std::size_t ms_consumed, std::size_t umc_len, bool source_r2010,
    std::int64_t delta_bits, std::int64_t source_bitsize, std::size_t type_code_bits,
    std::int16_t type_code, Diagnostics& diags, std::vector<std::uint8_t>* bytes,
    bool* resized, std::int64_t local_handle_stream_bit = -1, bool pad_one = false);

}
