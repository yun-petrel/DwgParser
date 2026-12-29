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
#include <span>
#include <string>
#include <vector>

#include "dwg/api/edit_ops_apply.hpp"
#include "dwg/core/objects/edit_ops.hpp"
#include "dwg/core/objects/layout_frame_codec.hpp"
#include "dwg/core/objects/layout_ops.hpp"
#include "dwg/core/objects/object_frame.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core {
class Document;
}

namespace dwg::api {

struct LayoutFamilyPlan {

    std::vector<core::objects::EditOpsReport::Added> added;

    std::set<std::uint64_t> pending_delete;

    std::set<std::uint64_t> auxiliary_handles;

    core::objects::BlockControlEntryDelta control_delta;
};

std::string PlanLayoutRenames(
    const dwg::core::Document& host_doc, std::span<const std::uint8_t> objects,
    const std::vector<dwg::core::objects::ObjectFrame>& frames, const std::vector<EditOp>& ops,
    std::vector<OpOutcome>* outcomes,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* rename_frames);

std::string PlanLayoutAddsDeletes(
    const dwg::core::Document& host_doc, const std::vector<dwg::core::objects::ObjectFrame>& frames,
    const std::vector<EditOp>& ops, dwg::core::DwgVersion version,
    const dwg::core::objects::FrameContext& ctx, std::vector<OpOutcome>* outcomes,
    LayoutFamilyPlan* plan, std::uint64_t* next_handle);

std::string ApplyLayoutFamilyAddsDeletes(
    const dwg::core::Document& host_doc, std::span<const std::uint8_t> objects,
    const std::vector<dwg::core::objects::ObjectFrame>& frames, const std::vector<EditOp>& ops,
    dwg::core::DwgVersion version, const dwg::core::objects::FrameContext& ctx,
    std::vector<OpOutcome>* outcomes, LayoutFamilyPlan* plan,
    std::vector<core::objects::EditOpsReport::Added>* added,
    std::set<std::uint64_t>* pending_delete, std::set<std::uint64_t>* auxiliary_handles,
    std::vector<std::pair<std::uint64_t, std::vector<std::uint8_t>>>* control_patches,
    std::set<std::uint64_t>* used_new_handles, std::uint64_t* max_handle);

std::string VerifyLayoutFamilyProduct(
    const std::string& out_path, const std::vector<std::uint8_t>& built,
    const std::vector<EditOp>& ops, const LayoutFamilyPlan& plan);

std::string PlanViewFits(
    const dwg::core::Document& fit_doc, std::span<const std::uint8_t> objects,
    const std::vector<dwg::core::objects::ObjectFrame>& frames, const std::vector<EditOp>& ops,
    std::vector<OpOutcome>* outcomes,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* fit_frames,
    std::map<std::size_t, dwg::core::objects::ViewFitPlan>* plans);

std::string ApplyViewFitPass(const std::string& source_name,
                             const std::vector<std::uint8_t>& first_product,
                             const std::vector<EditOp>& ops, std::vector<OpOutcome>* outcomes,
                             std::vector<std::uint8_t>* final_bytes);

std::string ApplyViewFitPassR2000(const std::string& source_name,
                                  const std::vector<std::uint8_t>& source,
                                  const std::vector<EditOp>& ops,
                                  std::vector<OpOutcome>* outcomes,
                                  std::vector<std::uint8_t>* final_bytes);

bool ApplyR2000FitLayerMix(const std::string& source_path, const std::string& out_path,
                           const std::vector<std::uint8_t>& source,
                           const std::vector<EditOp>& ops, EditOpsResult& result,
                           std::string* failure);

bool ApplyR2000FitValueMix(const std::string& source_path, const std::string& out_path,
                           const std::vector<std::uint8_t>& source,
                           const std::vector<EditOp>& ops, core::DwgVersion version,
                           EditOpsResult& result, std::string* failure);

bool ApplyR2000ViewFitIfNeeded(const std::string& source_path,
                               const std::string& out_path,
                               const std::vector<std::uint8_t>& source,
                               const std::vector<EditOp>& ops, EditOpsResult* result,
                               std::string* failure);

[[nodiscard]] const char* LayoutFamilyVersionGate(dwg::core::DwgVersion version,
                                                  bool has_view_fit, bool has_layout_rename);

[[nodiscard]] const char* R2000StructuralGate(dwg::core::DwgVersion version,
                                              bool has_transplant, bool has_table_shrink,
                                              bool has_table_row_remove,
                                              bool has_table_row_insert,
                                              bool has_table_col_insert,
                                              bool has_layout_add, bool has_layout_delete);

}
