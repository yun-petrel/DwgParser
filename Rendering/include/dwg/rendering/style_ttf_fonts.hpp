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

#include <memory>
#include <string>

#include "dwg/rendering/ttf_font.hpp"

namespace dwg::rendering {

struct StyleTtfFonts {

    struct Pair {
        std::shared_ptr<const TtfFont> primary;
        std::shared_ptr<const TtfFont> cjk;
    };

    [[nodiscard]] static Pair Resolve(const std::string& font_file);

    [[nodiscard]] static Pair ResolveFamily(const std::string& family, bool bold = false,
                                            bool italic = false, int charset = -1);

    [[nodiscard]] static std::string FamilyFileName(const std::string& family,
                                                    bool bold = false, bool italic = false,
                                                    int charset = -1);

    [[nodiscard]] static std::string DisplayFamily(const std::string& font_file);

    [[nodiscard]] static bool IsTtfName(const std::string& name);
};

}
