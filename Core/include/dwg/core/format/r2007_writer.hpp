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
#include <optional>
#include <span>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/format/build_sections.hpp"
#include "dwg/core/format/section_transform.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::format {

class R2007Writer {
public:

    static std::optional<std::vector<std::uint8_t>> TryRecopy(
        std::span<const std::uint8_t> source, Diagnostics& diags);

    static std::optional<std::vector<std::uint8_t>> TryBuild(
        std::span<const std::uint8_t> source, Diagnostics& diags,
        const SectionTransform& transform = {});

    struct BuildRequest {
        std::vector<std::uint8_t> plain_header;
        std::uint64_t random_seed = 0x9E3779B97F4A7C15ULL;

        std::uint64_t crc_seed = 0;

        std::uint64_t preview_source_address = 0;
        std::vector<BuildSection> sections;
    };
    static std::optional<std::vector<std::uint8_t>> TryBuildFromSections(
        const BuildRequest& request, Diagnostics& diags);
};

}
