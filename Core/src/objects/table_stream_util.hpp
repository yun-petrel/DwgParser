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

#include "dwg/core/io/bit_reader.hpp"

namespace dwg::core::objects {
namespace table_bit {

inline std::int64_t BdWidth(io::BitReader& br) {
    const std::int64_t at = br.BitPosition();
    const std::uint8_t code = static_cast<std::uint8_t>(br.ReadBits(2));
    if (code == 0) (void)br.ReadBits(64);
    return br.BitPosition() - at;
}

struct RawRef {
    std::int64_t at = 0;
    int code = 0;
    int counter = 0;
    std::uint64_t value = 0;
};

[[nodiscard]] inline bool WalkStreamRefs(std::span<const std::uint8_t> buf,
                                         std::int64_t start_bit, std::int64_t end_bit,
                                         std::vector<RawRef>* refs, std::string* why) {
    refs->clear();
    io::BitReader br(buf);
    br.SeekBits(start_bit);
    while (end_bit - br.BitPosition() >= 8) {
        const std::int64_t at = br.BitPosition();
        io::HandleReference h;
        try {
            h = br.ReadHandle();
        } catch (const io::BitStreamError& e) {
            *why = std::string("句柄流在 @") + std::to_string(at) + " 解不开：" + e.what();
            return false;
        }
        if (br.BitPosition() > end_bit) {
            *why = std::string("句柄流在 @") + std::to_string(at) + " 越过帧体尾";
            return false;
        }
        RawRef r;
        r.at = at;
        r.code = h.code;
        r.counter = static_cast<int>((br.BitPosition() - at) / 8) - 1;
        r.value = h.value;
        refs->push_back(r);
    }
    return true;
}

}
}
