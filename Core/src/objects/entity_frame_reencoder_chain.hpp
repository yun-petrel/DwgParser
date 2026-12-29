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
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/entity_common_section.hpp"
#include "dwg/core/objects/entity_frame_reencoder.hpp"
#include "dwg/core/objects/handle_stream_writer.hpp"
#include "dwg/core/version.hpp"

#include "entity_frame_reencoder_scope.hpp"

namespace dwg::core::objects {
namespace {

bool IsChainStampedFamily(std::int16_t type_code) {
    return type_code == 0x13 || type_code == 0x12 || type_code == 0x11 || type_code == 0x4D ||
           type_code == 0x01;
}

const EntityChainStamp* SelectChainStamp(const EntityChainStampMap* stamps, std::uint64_t own,
                                         std::int16_t type_code, DwgVersion src,
                                         DwgVersion dst) {
    if (stamps == nullptr || dst != DwgVersion::kAc1015 || src == DwgVersion::kAc1015 ||
        !IsChainStampedFamily(type_code))
        return nullptr;
    const auto it = stamps->find(own);
    return it == stamps->end() ? nullptr : &it->second;
}

EntityCommonSection WithChainStamp(EntityCommonSection sec, const EntityChainStamp* stamp) {
    if (stamp != nullptr) sec.common.no_links = stamp->no_links;
    return sec;
}

struct ChainWriteContext {
    const EntityChainStamp* stamp = nullptr;
    EntityCommonSection sec;
};

ChainWriteContext ChainWrite(const EntityChainStampMap* stamps, EntityCommonSection sec,
                             std::uint64_t own, std::int16_t type_code, DwgVersion src,
                             DwgVersion dst) {
    ChainWriteContext ctx;
    ctx.stamp = SelectChainStamp(stamps, own, type_code, src, dst);
    ctx.sec = WithChainStamp(sec, ctx.stamp);
    return ctx;
}

std::int64_t WriteCrossFamilyStringFlag(io::BitWriter& bw, std::span<const std::uint8_t> data,
                                        std::int64_t expect_geom_end, std::int16_t type_code,
                                        DwgVersion src, DwgVersion dst, bool wrote_string_region) {

    const bool src_frame_has_string_region =
        IsR2007Plus(src) && (WritesStringRegion(type_code) || wrote_string_region);
    const std::int64_t flag_bits =
        src_frame_has_string_region ? 0 : (IsR2007Plus(src) ? 1 : 0);
    std::int64_t hs_in_body = expect_geom_end + flag_bits;
    if (flag_bits > 0) {
        if (IsR2007Plus(dst)) {
            if (IsR2007Plus(src)) {
                bw.CopyBitsFrom(data, expect_geom_end, 1);
            } else {
                bw.WriteB(false);
            }
        }
    } else if (IsR2007Plus(dst) && !IsR2007Plus(src)) {
        if (!wrote_string_region) bw.WriteB(false);
        hs_in_body = expect_geom_end;
    }
    return hs_in_body;
}

bool TryWriteStampedHandleStream(io::BitWriter& dst, std::span<const std::uint8_t> data,
                                 std::size_t ms_start, const EntityCommonSection& source_sec,
                                 const EntityCommonSection& write_sec, DwgVersion src,
                                 DwgVersion target, std::int16_t type_code,
                                 const EntityChainStamp& stamp, std::string* why) {
    EntityHandleStream parsed;
    if (!TryParseEntityHandleStream(data, ms_start, source_sec, src, &parsed, why)) return false;
    EntityHandleStream out_stream = parsed;
    out_stream.has_links_slots = !stamp.no_links;
    out_stream.prev = stamp.prev;
    out_stream.next = stamp.next;
    io::BitWriter tmp;
    if (!TryWriteEntityHandleStream(tmp, out_stream, write_sec.common, src, type_code,
                                    format::TargetShape::ForVersion(target), why))
        return false;
    const std::int64_t bits = tmp.BitPosition();
    dst.CopyBitsFrom(tmp.Take(), 0, bits);
    return true;
}

}
}
