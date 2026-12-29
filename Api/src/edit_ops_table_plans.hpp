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
#include <utility>
#include <vector>

#include "dwg/api/edit_ops_apply.hpp"
#include "dwg/core/objects/edit_ops.hpp"
#include "dwg/core/objects/object_frame.hpp"
#include "dwg/core/version.hpp"
#include "edit_ops_table_clone.hpp"
#include "edit_ops_table_column_insert.hpp"
#include "edit_ops_table_row_insert.hpp"
#include "edit_ops_table_row_shrink.hpp"
#include "edit_ops_transplant.hpp"

namespace dwg::core {
class Document;
}

namespace dwg::api {
namespace core = dwg::core;

namespace edit_ops_detail {

struct TableKnifePlanContext {

    const core::Document* host_doc = nullptr;
    const std::vector<std::uint8_t>* objects = nullptr;
    const std::vector<core::objects::ObjectFrame>* frames = nullptr;
    core::DwgVersion version = core::DwgVersion::kAc1015;
    const std::vector<EditOp>* ops = nullptr;

    const std::map<std::uint64_t, std::uint64_t>* layer_edits = nullptr;
    const std::map<std::uint64_t, bool>* layer_flag_edits = nullptr;
    const std::map<std::uint64_t, std::size_t>* value_index = nullptr;
    const std::set<std::uint64_t>* pending_delete = nullptr;
    const TransplantPlan* transplant = nullptr;

    std::vector<OpOutcome>* outcomes = nullptr;
    std::vector<core::objects::EditOpsReport::Added>* added = nullptr;
    std::vector<std::pair<std::uint64_t, std::vector<std::uint8_t>>>* control_patches =
        nullptr;
    std::set<std::uint64_t>* used_new_handles = nullptr;
    std::uint64_t* max_handle = nullptr;

    bool has_table_clone = false;
    bool has_table_shrink = false;
    bool has_table_row_remove = false;
    bool has_table_row_insert = false;
    bool has_table_col_insert = false;
};

struct TableKnifePlans {
    std::map<std::uint64_t, std::vector<std::uint8_t>> clone_host_frames;
    std::set<std::uint64_t> clone_aux_handles;
    std::vector<TableClonePlan> clone_plans;
    std::map<std::uint64_t, std::vector<std::uint8_t>> shrink_frames;
    std::vector<TableRowShrinkRecord> shrink_records;
    std::map<std::uint64_t, std::vector<std::uint8_t>> remove_frames;
    std::vector<TableRowRemoveRecord> remove_records;
    std::map<std::uint64_t, std::vector<std::uint8_t>> insert_frames;
    std::vector<TableRowInsertRecord> insert_records;
    std::map<std::uint64_t, std::vector<std::uint8_t>> col_insert_frames;
    std::vector<TableColumnInsertRecord> col_insert_records;
};

[[nodiscard]] std::string PlanTableKnifeFamilies(const TableKnifePlanContext& ctx,
                                                 TableKnifePlans* plans);

}
}
