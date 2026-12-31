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
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "dwg/api/edit_ops_apply.hpp"
#include "edit_ops_layers_internal.hpp"
#include "dwg/core/diagnostics.hpp"
#include "dwg/core/format/class_table.hpp"
#include "dwg/core/objects/edit_ops.hpp"
#include "dwg/core/objects/entity_frame_reencoder.hpp"
#include "dwg/core/objects/object_frame.hpp"
#include "utf8_path.hpp"

namespace dwg::core {
class Document;
namespace objects {
class ObjectFrame;
}
}

namespace dwg::api {
namespace core = dwg::core;

inline constexpr std::int16_t kTypeLine = 0x13;
inline constexpr std::int16_t kTypeCircle = 0x12;
inline constexpr std::int16_t kTypeArc = 0x11;
inline constexpr std::int16_t kTypeEllipse = 0x23;
inline constexpr std::int16_t kTypePoint = 0x1B;
inline constexpr std::int16_t kTypeTolerance = 0x2E;
inline constexpr std::int16_t kTypeLwPolyline = 0x4D;
inline constexpr std::int16_t kTypeLeader = 0x2D;
inline constexpr std::int16_t kTypeMText = 0x2C;
inline constexpr std::int16_t kTypeSolid = 0x1F;
inline constexpr std::int16_t kTypeText = 0x01;
inline constexpr std::int16_t kTypeAttrib = 0x02;
inline constexpr std::int16_t kTypeSeqEnd = 0x06;
inline constexpr std::int16_t kTypeInsert = 0x07;
inline constexpr std::int16_t kTypeSpline = 0x24;
inline constexpr std::int16_t kTypeHatch = 0x4E;

using path_io::ReadWhole;
using path_io::WriteWhole;

core::objects::EditOp ToCore(const EditOp& op);

[[nodiscard]] std::string ResolveAddEntityAttrs(
    const core::objects::EditOp& op,
    const std::map<std::string, std::uint64_t>& ltype_by_name,
    core::objects::FrameContext* ctx);

std::int16_t TypeCodeOf(EditOp::Kind kind);

struct BlockHeaderIndex {
    std::set<std::uint64_t> handles;
    std::map<std::string, std::uint64_t> by_name;
};

[[nodiscard]] BlockHeaderIndex CollectBlockHeaders(const core::Document& doc);

[[nodiscard]] std::string ResolveBlockHeader(const BlockHeaderIndex& index,
                                             core::objects::EditOp* op);

void ResolveDonorContext(
    const core::Document& doc, core::objects::FrameContext* ctx,
    std::map<std::string, std::uint64_t>* layer_by_name,
    std::set<std::uint64_t>* layer_record_handles, std::uint64_t* block_control_handle,
    BlockHeaderIndex* block_index);

struct BlockDefApplyOutcome {
    std::uint64_t block_header_handle = 0;
    std::uint64_t max_handle = 0;
    std::vector<core::objects::EditOpsReport::Added> added;
    std::uint64_t control_handle = 0;
    std::uint64_t control_entry = 0;
};

[[nodiscard]] std::string ApplyBlockDefinitionOp(
    const core::objects::EditOp& op, core::DwgVersion version,
    const std::vector<core::objects::ObjectFrame>& frames,
    const BlockHeaderIndex& block_index, const std::set<std::string>& batch_names,
    const core::objects::FrameContext& ctx, std::uint64_t max_handle,
    const std::set<std::uint64_t>& used_new_handles, BlockDefApplyOutcome* out);

struct BlockAttribApplyOutcome {
    std::uint64_t insert_handle = 0;
    std::uint64_t max_handle = 0;
    std::vector<core::objects::EditOpsReport::Added> added;
};

[[nodiscard]] std::string ApplyBlockReferenceAttribs(
    core::DwgVersion version, const core::objects::EditOp& op,
    const core::objects::FrameContext& ctx, std::uint64_t max_handle,
    const std::set<std::uint64_t>& used_new_handles, BlockAttribApplyOutcome* out);

std::optional<std::vector<std::uint8_t>> RewriteHandles(
    std::span<const std::uint8_t> section,
    const std::function<std::int64_t(std::uint64_t)>& map_offset,
    const std::vector<std::pair<std::uint64_t, std::uint64_t>>& extra,
    const std::set<std::uint64_t>& skip_handles);

EditOpsResult ApplyEditOpsR2000(const std::string& source_path, const std::string& out_path,
                                const std::vector<EditOp>& ops);

bool ApplyR2000ValueOps(const std::string& source_path, const std::string& out_path,
                        const std::vector<EditOp>& ops, core::DwgVersion version,
                        const core::objects::GeometryEditMap& edit_map,
                        const std::map<std::uint64_t, std::vector<std::size_t>>& value_op_indices,
                        EditOpsResult& result, std::string* failure);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> RunR2000ValueOpsBytes(
    const std::string& source_path, const std::vector<std::uint8_t>& source,
    const std::vector<EditOp>& ops, core::DwgVersion version,
    const core::objects::GeometryEditMap& edit_map,
    const std::map<std::uint64_t, std::vector<std::size_t>>& value_op_indices,
    EditOpsResult& result, std::string* failure);

bool ApplyR2000LayerOps(const std::string& source_path, const std::string& out_path,
                        const std::vector<EditOp>& ops, EditOpsResult& result,
                        std::string* failure);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> RunR2000LayerOps(
    const std::string& source_path, const std::vector<std::uint8_t>& source,
    const std::vector<EditOp>& ops, EditOpsResult& result, std::string* failure);

bool ApplyR2000TableShrink(const std::string& source_path, const std::string& out_path,
                           const std::vector<EditOp>& ops, EditOpsResult& result,
                           std::string* failure);

[[nodiscard]] std::string TableCellRejectReason(const core::Document& doc, const EditOp& op);

struct DimHostAnchors {
    std::uint64_t acad_appid_handle = 0;
    std::uint64_t block_control_handle = 0;
};
[[nodiscard]] DimHostAnchors ResolveDimHostAnchors(const core::Document& doc);

struct ValueShift {
    std::uint64_t old_end = 0;
    std::int64_t delta = 0;
};

std::vector<std::uint64_t> ResolveTableCellMirrors(const core::Document& doc,
                                                   std::uint64_t table_handle, int row,
                                                   int col);

[[nodiscard]] std::string SyncTableCellMirrors(
    const core::Document& doc, core::DwgVersion version, const std::vector<EditOp>& ops,
    const std::vector<OpOutcome>& outcomes, const std::vector<std::uint8_t>& objects,
    const std::map<std::uint64_t, std::size_t>& frame_by_handle,
    const std::vector<core::objects::ObjectFrame>& frames,
    core::objects::GeometryEditMap* edit_map, std::uint64_t* max_handle,
    std::set<std::uint64_t>* used_new_handles,
    std::vector<core::objects::EditOpsReport::Added>* added,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* value_frames,
    std::vector<ValueShift>* value_shifts);

struct EntityAttrPlanOp {
    enum class Field : std::uint8_t {
        kColor,
        kLinetype,
        kLineWeight,
        kDimStyle,
        kTextStyle,
        kTableStyle,
    };
    Field field = Field::kColor;
    std::int16_t color = 0;
    std::int16_t line_weight_raw = 0;
    std::uint8_t ltype_flags = 0;
    std::uint64_t target_handle = 0;
};

struct EntityAttrPlanContext {
    const std::vector<EditOp>* ops = nullptr;
    const std::map<std::uint64_t, std::size_t>* frame_by_handle = nullptr;
    const std::set<std::uint64_t>* pending_delete = nullptr;
    const std::set<std::uint64_t>* layer_entity_handles = nullptr;
    const core::Document* doc = nullptr;
    const std::map<std::string, std::uint64_t>* ltype_by_name = nullptr;
    const std::map<std::string, std::uint64_t>* style_by_name = nullptr;
    const std::map<std::string, std::uint64_t>* dimstyle_by_name = nullptr;
    const std::map<std::string, std::uint64_t>* tablestyle_by_name = nullptr;
};

void PlanEntityAttrOps(
    const EntityAttrPlanContext& ctx, EditOpsResult* result,
    std::map<std::uint64_t, std::vector<EntityAttrPlanOp>>* plan,
    std::map<std::uint64_t, std::vector<std::size_t>>* plan_indices);

std::string ApplyValueKnifeFrames(
    const std::vector<core::objects::ObjectFrame>& frames,
    const std::vector<std::uint8_t>& objects, core::DwgVersion version,
    core::Diagnostics& diags, const core::format::ClassTable& classes,
    const core::objects::GeometryEditMap& edit_map,
    const std::map<std::uint64_t, double>& dimstyle_scale,
    const std::map<std::uint64_t, std::uint64_t>& layer_edits,
    const std::map<std::uint64_t, std::vector<edit_ops_detail::LayerRecordOp>>&
        layer_record_ops,
    const std::map<std::uint64_t, std::vector<std::size_t>>& layer_op_indices,
    const std::map<std::uint64_t, std::vector<std::size_t>>& layer_record_op_indices,
    const std::map<std::uint64_t, std::vector<EntityAttrPlanOp>>& attr_plan,
    const std::map<std::uint64_t, std::vector<std::size_t>>& attr_plan_indices,
    const std::map<std::uint64_t, std::vector<std::size_t>>& value_op_indices,
    std::vector<OpOutcome>* outcomes,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* value_frames,
    std::vector<ValueShift>* value_shifts);

[[nodiscard]] std::string MergeBlockControlEntries(
    const std::map<std::uint64_t, std::vector<std::uint64_t>>& control_entries,
    std::span<const std::uint8_t> objects, core::DwgVersion version,
    const std::map<std::uint64_t, std::size_t>& frame_by_handle,
    const std::vector<core::objects::ObjectFrame>& frames,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* value_frames,
    std::vector<ValueShift>* value_shifts);

struct OpFlags {
    bool has_value = false;
    bool has_structural = false;
    bool any_unsupported = false;
    bool has_layer = false;
    bool has_attr = false;
    bool has_rename = false;
    bool has_transplant = false;
    bool has_table_clone = false;
    bool has_table_shrink = false;
    bool has_table_row_remove = false;
    bool has_table_row_insert = false;
    bool has_table_col_insert = false;
    bool has_view_fit = false;
    bool has_layout_rename = false;
    bool has_layout_add = false;
    bool has_layout_delete = false;
    bool has_add_layer = false;
    bool has_delete_layer = false;
    bool has_delete_block = false;
};

OpFlags ClassifyOps(const std::vector<EditOp>& ops, std::vector<OpOutcome>* outcomes);

[[nodiscard]] std::string PlanLayerAdditions(
    const core::Document& host_doc, std::span<const std::uint8_t> objects,
    const std::vector<core::objects::ObjectFrame>& frames,
    const std::map<std::uint64_t, std::size_t>& frame_by_handle,
    core::DwgVersion version, const std::vector<EditOp>& ops,
    const std::map<std::string, std::uint64_t>& ltype_by_name,
    std::vector<OpOutcome>* outcomes,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* value_frames,
    std::vector<ValueShift>* value_shifts,
    std::vector<core::objects::EditOpsReport::Added>* added,
    std::set<std::uint64_t>* used_new_handles, std::uint64_t* max_handle,
    std::map<std::string, std::uint64_t>* layer_by_name,
    std::set<std::uint64_t>* layer_record_handles,
    std::set<std::uint64_t>* added_layer_handles);

[[nodiscard]] std::string PlanSymbolDeletions(
    const core::Document& host_doc, std::span<const std::uint8_t> objects,
    const std::vector<core::objects::ObjectFrame>& frames,
    const std::map<std::uint64_t, std::size_t>& frame_by_handle,
    core::DwgVersion version, const std::vector<EditOp>& ops,
    std::vector<OpOutcome>* outcomes, std::set<std::uint64_t>* pending_delete,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* value_frames,
    std::vector<ValueShift>* value_shifts,
    std::map<std::string, std::uint64_t>* layer_by_name,
    std::set<std::uint64_t>* layer_record_handles);

[[nodiscard]] std::string ApplyAddLayerRecordPatches(
    const std::map<std::uint64_t, std::vector<edit_ops_detail::LayerRecordOp>>& ops_by_handle,
    const std::map<std::uint64_t, std::vector<std::size_t>>& op_indices,
    core::DwgVersion version, const std::set<std::uint64_t>& added_layer_handles,
    std::vector<core::objects::EditOpsReport::Added>* added,
    std::vector<OpOutcome>* outcomes);

[[nodiscard]] std::string PlanSymbolRenames(
    const core::Document& doc, std::span<const std::uint8_t> objects,
    const std::vector<core::objects::ObjectFrame>& frames,
    const std::map<std::uint64_t, std::size_t>& frame_by_handle, core::DwgVersion version,
    std::uint16_t codepage, const std::vector<EditOp>& ops, std::vector<OpOutcome>* outcomes,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* rename_frames);

[[nodiscard]] bool ApplyR2000RenameOps(
    const std::string& source_path, const std::string& out_path,
    const std::vector<EditOp>& ops, EditOpsResult* result, std::string* failure);

[[nodiscard]] std::string RegisterValueOps(
    const std::vector<EditOp>& ops, std::vector<OpOutcome>* outcomes,
    core::DwgVersion version, core::objects::GeometryEditMap* edit_map,
    std::map<std::uint64_t, std::vector<std::size_t>>* value_op_indices,
    std::set<std::uint64_t>* transform_handles,
    std::map<std::uint64_t, double>* dimstyle_scale);

[[nodiscard]] std::string MergeBlockControlPatches(
    std::vector<std::pair<std::uint64_t, std::vector<std::uint8_t>>>* patches,
    const std::map<std::uint64_t, std::size_t>& frame_by_handle,
    const std::vector<core::objects::ObjectFrame>& frames,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* value_frames,
    std::vector<ValueShift>* value_shifts);

bool TryEmitDimensionBlock(
    core::DwgVersion version, const core::objects::EditOp& op, std::int16_t type_code,
    std::uint64_t dim_handle, const core::objects::FrameContext& frame_ctx,
    const DimHostAnchors& anchors, std::span<const std::uint8_t> objects,
    const std::vector<core::objects::ObjectFrame>& frames, std::uint64_t* max_handle,
    std::set<std::uint64_t>* used_new_handles,
    std::vector<core::objects::EditOpsReport::Added>* added,
    std::set<std::uint64_t>* block_frame_handles,
    std::map<std::uint64_t, std::vector<std::uint64_t>>* control_entries,
    std::string* why);

[[nodiscard]] std::string MergeReplacementFrames(
    const std::map<std::uint64_t, std::vector<std::uint8_t>>& first, const char* first_label,
    const std::map<std::uint64_t, std::vector<std::uint8_t>>& second, const char* second_label,
    const std::vector<core::objects::ObjectFrame>& frames,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* value_frames,
    std::vector<ValueShift>* value_shifts);

}
