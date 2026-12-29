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
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "dwg/api/edit_ops_apply.hpp"
#include "dwg/core/diagnostics.hpp"
#include "dwg/core/format/section_transform.hpp"
#include "dwg/core/objects/edit_ops.hpp"
#include "dwg/core/objects/object_frame.hpp"
#include "dwg/core/version.hpp"
#include "edit_ops_apply_internal.hpp"
#include "edit_ops_layout.hpp"
#include "edit_ops_table_clone.hpp"
#include "edit_ops_table_row_shrink.hpp"
#include "edit_ops_transplant.hpp"

namespace dwg::core {
class Document;
}

namespace dwg::api {
namespace core = dwg::core;

using RejectSink =
    std::function<void(std::size_t index, std::uint64_t handle, std::string reason)>;

struct GuardInput {

    std::span<const std::uint8_t> source;

    std::string source_path;

    std::string out_path;

    core::DwgVersion version = core::DwgVersion::kAc1015;

    std::span<const std::uint8_t> objects;

    std::span<const core::objects::ObjectFrame> frames;

    std::span<const std::uint8_t> handles;

    const std::vector<EditOp>* ops = nullptr;

    std::vector<OpOutcome>* outcomes = nullptr;

    core::Diagnostics* diags = nullptr;
};

struct GuardPlans {

    const LayoutFamilyPlan* layout = nullptr;

    bool has_layout_add_delete = false;

    bool has_view_fit = false;

    const edit_ops_detail::TransplantPlan* transplant = nullptr;

    bool has_transplant = false;

    const std::vector<edit_ops_detail::TableClonePlan>* clone = nullptr;

    const std::vector<edit_ops_detail::TableRowShrinkRecord>* shrink = nullptr;

    const std::vector<edit_ops_detail::TableRowRemoveRecord>* remove = nullptr;

    const std::set<std::uint64_t>* pending_delete = nullptr;

    const std::map<std::uint64_t, std::vector<std::uint8_t>>* value_frames = nullptr;

    const std::vector<ValueShift>* value_shifts = nullptr;

    const std::vector<core::objects::EditOpsReport::Added>* added = nullptr;
};

struct GuardProduct {

    std::vector<std::uint8_t> objects;

    std::vector<std::uint8_t> handles;

    std::optional<std::vector<std::uint8_t>> built;
};

[[nodiscard]] GuardInput MakeGuardInput(
    std::span<const std::uint8_t> source, const std::string& source_path,
    const std::string& out_path, core::DwgVersion version,
    std::span<const std::uint8_t> objects,
    std::span<const core::objects::ObjectFrame> frames, std::span<const std::uint8_t> handles,
    const std::vector<EditOp>* ops, std::vector<OpOutcome>* outcomes,
    core::Diagnostics* diags);

[[nodiscard]] GuardPlans MakeGuardPlans(
    const LayoutFamilyPlan* layout, bool has_layout_add_delete, bool has_view_fit,
    const edit_ops_detail::TransplantPlan* transplant, bool has_transplant,
    const std::vector<edit_ops_detail::TableClonePlan>* clone,
    const std::vector<edit_ops_detail::TableRowShrinkRecord>* shrink,
    const std::vector<edit_ops_detail::TableRowRemoveRecord>* remove,
    const std::set<std::uint64_t>* pending_delete,
    const std::map<std::uint64_t, std::vector<std::uint8_t>>* value_frames,
    const std::vector<ValueShift>* value_shifts,
    const std::vector<core::objects::EditOpsReport::Added>* added);

[[nodiscard]] std::string VerifyProductFamilies(const GuardInput& in, const GuardPlans& plans,
                                                const std::vector<std::uint8_t>& built);

[[nodiscard]] std::string ApplyLayoutAndViewFitStages(
    const GuardInput& in, const GuardPlans& plans,
    std::optional<std::vector<std::uint8_t>>* built);

[[nodiscard]] std::string RebuildObjectAndHandleSections(const GuardInput& in,
                                                         const GuardPlans& plans,
                                                         GuardProduct* out);

}
