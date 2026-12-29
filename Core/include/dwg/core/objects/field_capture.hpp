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
#include <string>
#include <vector>

namespace dwg::core {

struct FieldChildValue {
    std::string key;
    std::int32_t data_type = 0;
    std::int64_t long_value = 0;
    double double_value = 0.0;
    std::string string_value;

    std::int32_t format_flags = -1;

    std::int32_t unit_type = -1;
};

struct FieldCapture {
    std::uint64_t handle = 0;
    std::uint64_t own_handle = 0;
    std::int32_t unknown_bs = 0;
    std::int32_t num_childs = 0;
    bool is_xdic_missing = false;
    bool has_ds_data = false;
    std::int32_t num_reactors = 0;

    std::string id;
    std::string code;
    std::string format1;
    std::string format2;

    std::int32_t evaluation_option = 0;
    std::int32_t filing_option = 0;
    std::int32_t field_state = 0;
    std::int32_t evaluation_status = 0;
    std::int32_t evaluation_error_code = 0;
    std::string evaluation_error_msg;

    std::int32_t value_data_type = 0;
    std::int64_t value_long = 0;
    double value_double = 0.0;
    std::string value_string;
    std::string value_string_301;
    std::int32_t value_string_length_98 = 0;
    std::int32_t num_child_values = 0;
    std::vector<FieldChildValue> child_values;

    std::int32_t main_fmt = -1;
    std::int32_t unknown_z1 = 0;
    std::int32_t main_unit_type = -1;
    std::string main_format_string_300;
    std::string main_value_string_302;
    std::string child_format_string_300;
    std::string child_value_string_302;
    std::vector<std::string> central_strings;
    std::int64_t string_area_start_bit = -1;
    std::int64_t string_area_end_bit = -1;

    bool captured = false;
    std::int64_t walk_end_bit = -1;
    std::string fail_reason;
    std::int64_t fail_bit = -1;
};

}
