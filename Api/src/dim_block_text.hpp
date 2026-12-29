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
#include <vector>

#include "dwg/api/database.hpp"

namespace dwg::api {

[[nodiscard]] const EntityInfo* FindDimBlockText(std::uint64_t dim_block_handle,
                                                 std::span<const EntityInfo> entities,
                                                 std::span<const BlockHeaderInfo> blocks);

void ApplyDimBlockText(EntityInfo& dim, const EntityInfo& mtext,
                       bool display_text_only = false);

std::vector<EntityInfo> WithDimBlockTexts(std::span<const EntityInfo> entities,
                                          std::span<const BlockHeaderInfo> blocks);

void FillAngularDimBlockTexts(std::span<EntityInfo> entities,
                              std::span<const BlockHeaderInfo> blocks);

}
