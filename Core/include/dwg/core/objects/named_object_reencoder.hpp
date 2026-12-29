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
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/version.hpp"

namespace dwg::core::format {
class ClassTable;
}

namespace dwg::core::objects {

enum class NamedObjectStatus : std::uint8_t {
    kOutOfScope = 0,
    kReencoded = 1,
    kRefused = 2,
};

struct NamedObjectFrame {
    NamedObjectStatus status = NamedObjectStatus::kOutOfScope;
    std::vector<std::uint8_t> bytes;
    std::uint64_t own_handle = 0;
    std::int16_t raw_type_code = 0;
    std::int16_t canonical_type_code = 0;
    std::string why;

    std::string note;

    struct DesignLoss {
        std::string field;
        std::string source_value;
        std::string reason;
    };
    std::vector<DesignLoss> design_loss;
};

[[nodiscard]] bool IsNamedObjectScopeCode(std::int16_t canonical_type_code) noexcept;

struct LtypeTableOrder {
    std::vector<std::uint64_t> entries;
    std::uint64_t byblock = 0;
    std::uint64_t bylayer = 0;
};

[[nodiscard]] NamedObjectFrame ReencodeNamedObjectFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion source,
    DwgVersion target, const dwg::core::format::ClassTable* classes,
    const std::vector<std::pair<std::uint64_t, std::uint32_t>>* handle_map = nullptr,
    const LtypeTableOrder* ltype_order = nullptr, std::uint16_t legacy_codepage = 0,

    const std::set<std::uint64_t>* neutralized_handles = nullptr);

}
