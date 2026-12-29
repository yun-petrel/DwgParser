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
#include "dwg/core/objects/object_frame.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core {
class Document;
}

namespace dwg::api::edit_ops_detail {

struct TransplantFace {
    std::uint64_t dst = 0;
    std::uint64_t donor = 0;
    int rows = 0;
    int cols = 0;
    bool is_table = false;
};

struct TransplantPlan {

    std::map<std::uint64_t, std::vector<std::uint8_t>> frames;
    std::vector<TransplantFace> faces;

    std::map<std::uint64_t, std::vector<std::uint8_t>> block_frames;
    std::vector<std::uint64_t> block_register;
    std::map<std::uint64_t, std::int16_t> added_types;

    std::set<std::uint64_t> demolish_handles;
    std::vector<std::uint64_t> demolish_block_headers;
};

[[nodiscard]] std::string PlanTransplantTable(
    const dwg::core::Document& target_doc,
    const std::vector<std::uint8_t>& target_objects,
    const std::vector<dwg::core::objects::ObjectFrame>& target_frames,
    dwg::core::DwgVersion target_version, const EditOp& op,
    const std::set<std::uint64_t>& value_edit_handles,
    const std::set<std::uint64_t>& pending_delete,
    const std::set<std::uint64_t>& layer_edit_handles,
    const std::set<std::uint64_t>& already_transplanted, std::uint64_t max_handle,
    std::uint64_t target_block_control_handle, TransplantPlan* plan);

[[nodiscard]] std::string PlanTransplants(
    const dwg::core::Document& host_doc,
    const std::vector<std::uint8_t>& host_objects,
    const std::vector<dwg::core::objects::ObjectFrame>& frames,
    dwg::core::DwgVersion version, const std::vector<EditOp>& ops,
    const std::set<std::uint64_t>& value_edit_handles,
    const std::set<std::uint64_t>& pending_delete,
    const std::set<std::uint64_t>& layer_edit_handles, std::uint64_t max_handle,
    std::uint64_t target_block_control_handle, std::vector<OpOutcome>* outcomes,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* frames_out,
    TransplantPlan* plan);

[[nodiscard]] std::string VerifyTransplantProduct(const dwg::core::Document& product_doc,
                                                  const TransplantPlan& plan);

}
