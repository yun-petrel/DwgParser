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
#include <vector>

#include "dwg/core/document.hpp"

namespace dwg::core::objects {

struct EedAuditResult {
    int sliced = 0;
    int chunks = 0;
    int unregistered = 0;
    int abandon = 0;
    int col_mtext = 0;
    int col_chunks = 0;
    int bb01 = 0;
    int bb00 = 0;
    int bb_signed_trap = 0;

    std::vector<std::string> col_handles;

    std::vector<std::string> abandon_lines;
};

[[nodiscard]] EedAuditResult EedAuditOf(std::span<const std::uint8_t> data,
                                        const Document& doc);

}
