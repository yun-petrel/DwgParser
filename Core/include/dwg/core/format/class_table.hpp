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
#include <string_view>
#include <vector>

#include "dwg/core/version.hpp"

namespace dwg::core::format {

struct ClassRecord {
    std::int16_t number = 0;
    std::int16_t proxy_flag = 0;
    std::string app_name;
    std::string cpp_name;
    std::string dxf_name;
    bool zombie = false;
    std::int16_t item_class_id = 0;

    std::int32_t num_instances = 0;
    std::int32_t dwg_version = 0;
    std::int32_t maint_version = 0;
    std::int32_t unknown_1 = 0;
    std::int32_t unknown_2 = 0;
};

[[nodiscard]] std::int16_t ClassFixedCodeOf(std::string_view dxf_name) noexcept;

[[nodiscard]] std::vector<std::uint8_t> EncodeClassesSection(
    std::span<const ClassRecord> records, DwgVersion target_version);

class ClassTable {
public:

    [[nodiscard]] static ClassTable Parse(std::span<const std::uint8_t> data,
                                          DwgVersion source_version);

    [[nodiscard]] bool Empty() const noexcept { return records_.empty(); }
    [[nodiscard]] const std::vector<ClassRecord>& Records() const noexcept { return records_; }

    [[nodiscard]] std::string_view NameOf(std::int16_t type_code) const noexcept;

    [[nodiscard]] std::int16_t Normalize(std::int16_t type_code) const noexcept;

    [[nodiscard]] static std::string_view CanonicalName(std::int16_t canonical_code) noexcept;

    [[nodiscard]] static ClassTable AdoptForTest(std::vector<ClassRecord> records);

private:
    std::vector<ClassRecord> records_;
};

}
