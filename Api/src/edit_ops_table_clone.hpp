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
#include <string>
#include <vector>

#include "dwg/api/edit_ops_apply.hpp"
#include "dwg/core/objects/edit_ops.hpp"
#include "dwg/core/objects/object_frame.hpp"
#include "dwg/core/version.hpp"
#include "edit_ops_transplant.hpp"

namespace dwg::core {
class Document;
}

namespace dwg::api::edit_ops_detail {

struct TableClonePlan {

    std::vector<core::objects::EditOpsReport::Added> added;

    std::vector<TransplantFace> faces;
    std::uint64_t new_table = 0;
    std::uint64_t src_block = 0;
    std::uint64_t new_block = 0;
    std::size_t member_count = 0;

    std::uint64_t host_handle = 0;
    std::vector<std::uint8_t> host_frame;

    std::uint64_t control_handle = 0;
    std::vector<std::uint8_t> control_frame;
};

[[nodiscard]] std::string PlanTableClone(
    const dwg::core::Document& host_doc, const std::vector<std::uint8_t>& objects,
    const std::vector<dwg::core::objects::ObjectFrame>& frames,
    dwg::core::DwgVersion version, const EditOp& op, std::uint64_t alloc_base,
    const std::set<std::uint64_t>& value_edit_handles,
    const std::set<std::uint64_t>& pending_delete,
    const std::set<std::uint64_t>& layer_edit_handles,
    const std::set<std::uint64_t>& already_transplanted, TableClonePlan* plan);

[[nodiscard]] std::string PlanTableClones(
    const dwg::core::Document& host_doc, const std::vector<std::uint8_t>& objects,
    const std::vector<dwg::core::objects::ObjectFrame>& frames,
    dwg::core::DwgVersion version, const std::vector<EditOp>& ops,
    const std::set<std::uint64_t>& value_edit_handles,
    const std::set<std::uint64_t>& pending_delete,
    const std::set<std::uint64_t>& layer_edit_handles,
    const std::vector<TransplantFace>& transplant_faces,
    std::vector<OpOutcome>* outcomes,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* host_frames,
    std::set<std::uint64_t>* aux_handles,
    std::vector<core::objects::EditOpsReport::Added>* added,
    std::vector<std::pair<std::uint64_t, std::vector<std::uint8_t>>>* control_patches,
    std::set<std::uint64_t>* used_new_handles, std::uint64_t* max_handle,
    std::vector<TableClonePlan>* plans);

[[nodiscard]] std::string VerifyCloneProduct(const dwg::core::Document& product_doc,
                                             const TableClonePlan& plan);

bool RejectR2000TableCloneIfNeeded(bool has_table_clone, dwg::core::DwgVersion version,
                                   const std::vector<EditOp>& ops,
                                   std::vector<OpOutcome>* outcomes, std::string* failure);

}
