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
#include <string>
#include <string_view>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/format/section.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::format {

struct SectionRecord {
    int number = 0;
    std::uint32_t address = 0;
    std::uint32_t size = 0;
    std::string name;
};

class ContainerR2000 {
public:

    [[nodiscard]] static std::optional<ContainerR2000> TryParse(
        std::span<const std::uint8_t> file, Diagnostics& diags);

    [[nodiscard]] DwgVersion Version() const noexcept { return version_; }
    [[nodiscard]] const std::vector<SectionRecord>& Records() const noexcept { return records_; }
    [[nodiscard]] const std::vector<Section>& Sections() const noexcept { return sections_; }

    [[nodiscard]] std::optional<SectionRecord> FindSection(std::string_view name) const noexcept;

    [[nodiscard]] const std::vector<std::pair<std::uint64_t, std::uint32_t>>& ObjectMap()
        const noexcept {
        return object_map_;
    }

private:
    ContainerR2000() = default;

    bool ParseLocatorRecords(std::span<const std::uint8_t> file, Diagnostics& diags);
    void BuildSections(std::span<const std::uint8_t> file);
    bool ParseObjectMap(std::span<const std::uint8_t> file, Diagnostics& diags);

    DwgVersion version_ = DwgVersion::kAc1015;
    std::vector<SectionRecord> records_;
    std::vector<Section> sections_;
    std::vector<std::pair<std::uint64_t, std::uint32_t>> object_map_;
};

}
