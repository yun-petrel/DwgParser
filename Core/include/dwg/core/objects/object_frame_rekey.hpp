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
#include <set>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/version.hpp"

namespace dwg::core::objects {

using HandleRekeyMap = std::map<std::uint64_t, std::uint64_t>;

struct FrameRefRecord {
    int code = 0;
    std::uint64_t value = 0;
    std::uint64_t resolved = 0;
};

[[nodiscard]] bool TryRekeyFrame(std::span<const std::uint8_t> frame, DwgVersion version,
                                 const HandleRekeyMap& map, bool cross_file,
                                 std::vector<std::uint8_t>* out, int* touched,
                                 std::string* why);

[[nodiscard]] bool TryRelayoutFrame(std::span<const std::uint8_t> frame, DwgVersion version,
                                    const HandleRekeyMap& map, bool cross_file,
                                    const std::set<std::uint64_t>* null_out,
                                    std::vector<std::uint8_t>* out, int* touched,
                                    std::string* why);

[[nodiscard]] bool TryRewriteFrameType(std::span<const std::uint8_t> frame, DwgVersion version,
                                       std::int16_t new_type, std::vector<std::uint8_t>* out,
                                       std::string* why);

[[nodiscard]] bool TryReemitFrameType(std::span<const std::uint8_t> frame, DwgVersion version,
                                      std::int16_t new_type, std::vector<std::uint8_t>* out,
                                      std::string* why);

[[nodiscard]] bool TryListFrameRefs(std::span<const std::uint8_t> frame, DwgVersion version,
                                    std::vector<FrameRefRecord>* refs, std::string* why);

[[nodiscard]] bool TryReadFrameOwnHandle(std::span<const std::uint8_t> frame,
                                         DwgVersion version, std::uint64_t* own,
                                         std::string* why);

void FinalizeFrameCrc(std::vector<std::uint8_t>* frame);

void WriteBitsBE(std::vector<std::uint8_t>& data, int bit_pos, std::uint64_t value, int bits);

}
