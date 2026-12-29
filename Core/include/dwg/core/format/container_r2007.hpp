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
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/format/section.hpp"

namespace dwg::core::format {

inline constexpr std::uint64_t kR2007DataAreaStart = 0x480;

inline constexpr std::size_t kR2007HeaderFieldsSize = 0x110;

struct R2007HeaderFields {
    std::uint64_t header_size = 0;
    std::uint64_t file_size = 0;
    std::uint64_t pages_map_correction = 0;
    std::uint64_t pages_map_offset = 0;
    std::uint64_t pages_map_id = 0;
    std::uint64_t header2_offset = 0;
    std::uint64_t pages_map_size_comp = 0;
    std::uint64_t pages_map_size_uncomp = 0;
    std::uint64_t pages_map_crc_uncomp = 0;
    std::uint64_t pages_amount = 0;
    std::uint64_t pages_max_id = 0;
    std::uint64_t num_sections = 0;
    std::uint64_t sections_map_size_comp = 0;
    std::uint64_t sections_map_id = 0;
    std::uint64_t sections_map_size_uncomp = 0;
    std::uint64_t sections_map_correction = 0;
    std::uint64_t sections_map_crc_uncomp = 0;
    std::uint64_t stream_version = 0;
    std::uint64_t crc_seed = 0;
    std::uint64_t crc_seed_encoded = 0;
    std::uint64_t random_seed = 0;
    std::uint64_t header_crc = 0;
};

struct R2007PageEntry {
    std::int64_t number = 0;
    std::int64_t size = 0;
    std::uint64_t address = 0;
};

struct R2007SectionPage {
    std::uint64_t offset = 0;
    std::uint64_t size = 0;
    std::int64_t number = 0;
    std::uint64_t uncomp_size = 0;
    std::uint64_t comp_size = 0;
    std::uint32_t checksum = 0;
    std::uint64_t crc = 0;
};

struct R2007SectionEntry {
    std::string name;
    std::int64_t data_size = 0;
    std::int64_t max_size = 0;
    std::int64_t encrypted = 0;
    std::int64_t encoded = 0;
    std::int64_t hashcode = 0;
    std::int64_t unknown = 0;
    std::vector<R2007SectionPage> pages;
};

class ContainerR2007 {
public:

    [[nodiscard]] static std::optional<ContainerR2007> TryParse(
        std::span<const std::uint8_t> file, Diagnostics& diags);

    [[nodiscard]] const R2007HeaderFields& Header() const noexcept { return header_; }
    [[nodiscard]] const std::vector<R2007PageEntry>& Pages() const noexcept { return pages_; }
    [[nodiscard]] const std::vector<R2007SectionEntry>& Sections() const noexcept {
        return sections_;
    }

    [[nodiscard]] bool TryGetPageAddress(std::int64_t number, std::uint64_t& address) const noexcept;

    [[nodiscard]] std::optional<Section> ReadSection(std::span<const std::uint8_t> file,
                                                     std::string_view name,
                                                     Diagnostics& diags) const;

    ContainerR2007(ContainerR2007&&) noexcept = default;
    ContainerR2007& operator=(ContainerR2007&&) noexcept = default;
    ContainerR2007(const ContainerR2007&) = delete;
    ContainerR2007& operator=(const ContainerR2007&) = delete;

private:
    ContainerR2007() = default;

    bool ReadHeader(std::span<const std::uint8_t> file, Diagnostics& diags);
    bool ReadPagesMap(std::span<const std::uint8_t> file, Diagnostics& diags);
    bool ReadSectionsMap(std::span<const std::uint8_t> file, Diagnostics& diags);

    R2007HeaderFields header_;
    std::vector<R2007PageEntry> pages_;
    std::vector<R2007SectionEntry> sections_;
};

namespace detail {

enum class R2007SystemMapKind : std::uint8_t {
    kPagesMap = 0,
    kSectionsMap = 1,
};

struct R2007SystemMapExpect {
    R2007SystemMapKind kind = R2007SystemMapKind::kPagesMap;
    std::uint64_t pages_amount = 0;
    std::uint64_t data_span = 0;
};

[[nodiscard]] bool R2007SystemMapStructure(std::span<const std::uint8_t> data,
                                           const R2007SystemMapExpect& expect) noexcept;

[[nodiscard]] std::optional<std::vector<std::uint8_t>> DecodeR2007SystemPage(
    std::span<const std::uint8_t> region, std::uint64_t size_comp,
    std::uint64_t size_uncomp, const R2007SystemMapExpect& expect,
    std::uint64_t expected_crc_uncomp = 0, bool* heuristic_used = nullptr);

struct RsDataPageLayout {
    std::uint32_t blocks = 0;
    std::uint64_t disk_size = 0;
};

[[nodiscard]] std::optional<RsDataPageLayout> RsDataPageLayoutOf(std::uint64_t comp) noexcept;

}

}
