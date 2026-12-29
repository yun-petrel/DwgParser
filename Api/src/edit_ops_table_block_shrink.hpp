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
#include <map>
#include <set>
#include <string>
#include <vector>

#include "edit_ops_apply_internal.hpp"
#include "edit_ops_table_row_shrink.hpp"
#include "dwg/core/objects/entity_frame_reencoder.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core {
class Document;
}

namespace dwg::api::edit_ops_detail {

struct ChainRelink {
    std::uint64_t handle = 0;
    bool has_prev = false;
    std::uint64_t new_prev = 0;
    bool has_next = false;
    std::uint64_t new_next = 0;
};

struct ChainRelinkPlan {
    std::vector<ChainRelink> relinks;
    bool head_change = false;
    std::uint64_t new_first = 0;
    std::uint64_t new_last = 0;
};

[[nodiscard]] std::string PlanTableRowShrinkBlockSyncs(
    const dwg::core::Document& doc, dwg::core::DwgVersion version,
    const std::vector<TableRowShrinkRecord>& records,
    const std::map<std::uint64_t, std::size_t>& frame_by_handle,
    const std::vector<dwg::core::objects::ObjectFrame>& frames,
    const std::vector<std::uint8_t>& objects,
    const std::set<std::uint64_t>& pending_delete,
    dwg::core::objects::GeometryEditMap* edit_map,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* value_frames,
    std::vector<ValueShift>* value_shifts,
    std::set<std::uint64_t>* planned_drops,
    ChainRelinkPlan* chain_relink = nullptr);

struct TableRowBlockSyncEntry {
    std::uint64_t table_handle = 0;
    int orig_rows = 0;
    int at = 0;
    int count = 0;
    bool insert = false;
};

[[nodiscard]] std::string PlanTableRowBlockSyncs(
    const dwg::core::Document& doc, dwg::core::DwgVersion version,
    const std::vector<TableRowBlockSyncEntry>& entries,
    const std::map<std::uint64_t, std::size_t>& frame_by_handle,
    const std::vector<dwg::core::objects::ObjectFrame>& frames,
    const std::vector<std::uint8_t>& objects,
    const std::set<std::uint64_t>& pending_delete,
    dwg::core::objects::GeometryEditMap* edit_map,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* value_frames,
    std::vector<ValueShift>* value_shifts,
    std::set<std::uint64_t>* planned_drops,
    std::vector<dwg::core::objects::EditOpsReport::Added>* added,
    std::uint64_t* max_handle, std::set<std::uint64_t>* used_new_handles);

}
