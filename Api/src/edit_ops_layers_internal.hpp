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

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "dwg/api/edit_ops_apply.hpp"

namespace dwg::api {
namespace edit_ops_detail {

struct LayerRecordOp {
    enum class Field : std::uint8_t { kFlags, kColor, kLinetype };
    Field field = Field::kFlags;
    bool has_locked = false;
    bool locked = false;
    bool has_on = false;
    bool on = true;
    bool has_frozen = false;
    bool frozen = false;
    int color = 0;
    std::uint64_t ltype_handle = 0;
};

struct LayerEditPlan {
    std::map<std::uint64_t, std::uint64_t> layer_edits;
    std::map<std::uint64_t, std::vector<std::size_t>> layer_op_indices;

    std::map<std::uint64_t, std::vector<LayerRecordOp>> layer_record_ops;
    std::map<std::uint64_t, std::vector<std::size_t>> layer_record_op_indices;

    std::map<std::uint64_t, bool> layer_flag_edits;
    std::map<std::uint64_t, std::vector<std::size_t>> layer_flag_op_indices;
};

struct LayerPlanContext {
    const std::vector<EditOp>* ops = nullptr;
    const std::map<std::uint64_t, std::size_t>* frame_by_handle = nullptr;
    const std::set<std::uint64_t>* pending_delete = nullptr;
    const std::map<std::uint64_t, std::vector<std::size_t>>* value_op_indices = nullptr;
    const std::set<std::uint64_t>* transform_handles = nullptr;
    const std::map<std::string, std::uint64_t>* layer_by_name = nullptr;
    const std::set<std::uint64_t>* layer_record_handles = nullptr;

    const std::map<std::string, std::uint64_t>* ltype_by_name = nullptr;
};

void PlanLayerEdits(const LayerPlanContext& ctx, EditOpsResult* result, LayerEditPlan* plan);

}
}
