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

#include <cctype>
#include <string>
#include <string_view>

namespace dwg::core::format {

struct ComplexProxyClass {
    bool refuse = false;
    std::string display;
};

inline ComplexProxyClass ClassifyComplexProxyClass(std::string_view dxf_name, int type_code) {
    std::string up;
    up.reserve(dxf_name.size());
    for (char c : dxf_name) {
        up.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    }
    if (up == "ARCALIGNEDTEXT" || up == "TCH_DBCONFIG" || up == "SUN") {
        return {true, up};
    }
    if (up.empty()) {
        if (type_code == 551 || type_code == 552) {
            return {true, "类名未解析，按原号码判"};
        }
        return {false, {}};
    }
    return {false, up};
}

}
