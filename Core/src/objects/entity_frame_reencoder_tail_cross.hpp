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
#include <cstdlib>
#include <span>
#include <string>

#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/entity_common_section.hpp"
#include "dwg/core/objects/handle_stream_transcode.hpp"
#include "dwg/core/objects/handle_stream_writer.hpp"
#include "dwg/core/version.hpp"

#include "entity_frame_reencoder_chain.hpp"
#include "dwg/core/objects/frame_tail_pad.hpp"

namespace dwg::core::objects {
namespace {

[[nodiscard]] bool WriteCrossFamilyTailFromSource(
    io::BitWriter& bw, std::span<const std::uint8_t> data, std::size_t ms_start,
    const EntityCommonSection& sec, DwgVersion src, DwgVersion dst, std::int16_t type_code,
    std::int64_t expect_geom_end, std::int64_t crc_bit, bool wrote_string_region,
    std::int64_t* delta_bits, std::int64_t* local_handle_stream_bit, bool* pad_one,
    std::string* why, std::size_t mleader_line_count = 0) {
    const bool ac1021_upgrade =
        dst == DwgVersion::kAc1021 && !IsR2007Plus(src) &&
        std::getenv("DWG_AC1021_TAIL_LEGACY") == nullptr;
    const std::int64_t before_flag = bw.BitPosition();
    const std::int64_t hs_tail = WriteCrossFamilyStringFlag(
        bw, data, expect_geom_end, type_code, src, dst, wrote_string_region);
    const std::int64_t flag_added = bw.BitPosition() - before_flag;
    if (ac1021_upgrade && flag_added > 0) *delta_bits += flag_added;

    if (src == DwgVersion::kAc1021 && !WritesStringRegion(type_code) && !IsR2007Plus(dst) &&
        !wrote_string_region) {
        *delta_bits -= 1;
    }

    *pad_one = TargetPadsWithOne(dst);
    *local_handle_stream_bit = bw.BitPosition();
    std::int64_t tail_end = crc_bit;
    if (ac1021_upgrade) {

        EntityHandleStream src_hs;
        std::string src_why;
        if (TryParseEntityHandleStream(data, ms_start, sec, src, &src_hs, &src_why)) {
            const std::int64_t refs_end = src_hs.end_bit - src_hs.pad_bits;
            if (refs_end >= hs_tail) tail_end = refs_end;
        }
    }
    return TranscodeEntityHandleStream(data, hs_tail, tail_end, sec, src, dst, type_code, bw,
                                       why, mleader_line_count);
}

}
}
