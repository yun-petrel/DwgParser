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

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/objects/object_stream_emitter.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::format {

struct R2000AssemblerSegment {
    enum class Kind : std::uint8_t {
        kLocatorSection,
        kObjectStream,
        kGap,
    };
    Kind kind = Kind::kLocatorSection;
    std::string name;
    int record_number = 0;

    std::optional<std::uint32_t> address_override;
    std::vector<std::uint8_t> data;

    std::vector<objects::ObjectStreamFrame> frames;

    bool encode_handles = false;
};

struct R2000AssemblerInput {

    std::array<std::uint8_t, 0x15> header_head{};

    DwgVersion version = DwgVersion::kAc1015;

    bool regenerate_second_header = false;
    std::vector<R2000AssemblerSegment> segments;
};

[[nodiscard]] std::optional<std::vector<std::uint8_t>> AssembleR2000Container(
    const R2000AssemblerInput& input, Diagnostics& diags);

[[nodiscard]] std::optional<R2000AssemblerInput> DecomposeR2000Container(
    std::span<const std::uint8_t> file, Diagnostics& diags, bool regenerate_handles = false,
    bool regenerate_second_header = false);

}
