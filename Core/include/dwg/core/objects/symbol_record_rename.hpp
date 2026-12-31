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

#include "dwg/core/version.hpp"

namespace dwg::core::objects {

[[nodiscard]] std::optional<std::vector<std::uint8_t>> RenameSymbolRecordFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    const std::string& expect_current, const std::string& new_name_utf8,
    std::uint16_t codepage, std::string* why);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> RenameInlineTvFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    std::int64_t tv_bit, const std::string& expect_current,
    const std::string& new_name_utf8, std::uint16_t codepage, std::string* why);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> RenameCentralTuAtFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    std::size_t tu_index, const std::string& expect_current, const std::string& new_name_utf8,
    std::string* why);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> RenameDictionaryKeyFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    std::size_t key_index, const std::string& expect_current, const std::string& new_name_utf8,
    std::uint16_t codepage, std::string* why);

}
