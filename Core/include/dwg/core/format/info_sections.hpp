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
#include "dwg/core/format/version_conversion.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::format {

enum class InfoDialect {
    kR18,
    kR2007,
    kR2010,
};

[[nodiscard]] InfoDialect InfoDialectOf(DwgVersion version) noexcept;

[[nodiscard]] std::optional<std::vector<std::uint8_t>> ReencodeAppInfo(
    std::span<const std::uint8_t> content, DwgVersion source, DwgVersion target);

[[nodiscard]] std::vector<std::uint8_t> AdaptAuxHeader(
    std::span<const std::uint8_t> content, DwgVersion source, DwgVersion target);

[[nodiscard]] bool ReencodeTargetInfoSections(std::vector<BuildSection>& sections, DwgVersion source,
                                             DwgVersion target, Diagnostics& diags,
                                             ConvertStats* stats);

}
