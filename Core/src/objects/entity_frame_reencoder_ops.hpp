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

#include <algorithm>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/entity_frame_reencoder.hpp"
#include "dwg/core/objects/frame_tail_pad.hpp"

namespace dwg::core::objects {
namespace {

inline std::string Hex64(std::uint64_t v) {
    std::string s;
    for (; v != 0; v >>= 4) s.push_back("0123456789ABCDEF"[v & 0xF]);
    std::reverse(s.begin(), s.end());
    return s;
}

inline void PatchRlBits(std::vector<std::uint8_t>& buf, std::size_t bit_offset,
                        std::uint32_t value) {
    for (int i = 0; i < 32; ++i) {
        const std::uint8_t byte_v =
            static_cast<std::uint8_t>((value >> (8 * (i / 8))) & 0xFF);
        const int bit_in_byte = i % 8;
        const bool one = ((byte_v >> (7 - bit_in_byte)) & 1u) != 0;
        const std::size_t idx = (bit_offset + i) / 8;
        const int off = static_cast<int>((bit_offset + i) % 8);
        if (one) {
            buf[idx] = static_cast<std::uint8_t>(buf[idx] | (0x80u >> off));
        } else {
            buf[idx] = static_cast<std::uint8_t>(buf[idx] & ~(0x80u >> off));
        }
    }
}

inline void EmitSeqEndSameShape(io::BitWriter& bw, std::span<const std::uint8_t> data,
                                std::int64_t common_end_bit, std::int64_t hs) {
    bw.CopyBitsFrom(data, common_end_bit, hs - common_end_bit);
}

inline bool TryReadMs(std::span<const std::uint8_t> data, std::size_t pos,
                      std::size_t& consumed, std::uint32_t& value) {
    std::uint32_t result = 0;
    std::size_t p = pos;
    for (int shift = 0; shift <= 15; shift += 15) {
        if (p + 2 > data.size()) return false;
        const std::uint16_t w = static_cast<std::uint16_t>(data[p] | (data[p + 1] << 8));
        p += 2;
        if ((w & 0x8000) == 0) {
            result |= static_cast<std::uint32_t>(w) << shift;
            value = result;
            consumed = p - pos;
            return true;
        }
        result |= static_cast<std::uint32_t>(w & 0x7FFF) << shift;
    }
    value = result;
    consumed = p - pos;
    return true;
}

inline GeometryEditStatus ApplyEdit(const GeometryEditMap* edits, std::uint64_t handle,
                                    std::int16_t type_code, const GeometryEditView& view,
                                    std::string* why) {
    if (edits == nullptr) return GeometryEditStatus::kNone;
    const auto it = edits->find(handle);
    if (it == edits->end()) return GeometryEditStatus::kNone;
    return it->second(type_code, view, why);
}

inline GeometryEditStatus ApplyEditUnviewed(const GeometryEditMap* edits, std::uint64_t handle,
                                            std::int16_t type_code, std::string* why) {
    return ApplyEdit(edits, handle, type_code, GeometryEditView{}, why);
}

}
}
