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

#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/objects/object_frame.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core {
class Diagnostics;
}

namespace dwg::core::objects {

struct HatchPatternLine {
    double angle = 0.0;
    double base_x = 0.0, base_y = 0.0;
    double off_x = 0.0, off_y = 0.0;
    std::vector<double> dashes;
};

struct HatchRing {
    std::vector<double> xs;
    std::vector<double> ys;
    bool closed = true;
    std::vector<double> bulges;
};

struct BlockDefItem {
    enum class Kind : std::uint8_t { kLine, kCircle, kArc, kText, kMText };
    Kind kind = Kind::kLine;
    double x1 = 0.0, y1 = 0.0;
    double x2 = 0.0, y2 = 0.0;
    double radius = 0.0;
    double start_angle = 0.0;
    double end_angle = 0.0;
    std::string text;
    double height = 0.0;
    double rotation = 0.0;
};

struct DimBlockItem {
    enum class Type : std::uint8_t { kLine, kSolid, kText };
    Type type = Type::kLine;
    double x1 = 0.0, y1 = 0.0;
    double x2 = 0.0, y2 = 0.0;
    double x3 = 0.0, y3 = 0.0;
    std::string text;
    double height = 0.0;
    double rotation = 0.0;
};

struct BlockAttribItem {
    std::string tag;
    std::string value;
    double x = 0.0, y = 0.0;
    double height = 0.0;
    double rotation = 0.0;
    std::int16_t halign = 0;
    std::int16_t valign = 0;
    double width_factor = 1.0;
    double align_x = 0.0, align_y = 0.0;
    std::int16_t flags = 0;
    std::int16_t lock_position = 0;
};

struct EditOp {
    enum class Kind : std::uint8_t {
        kDelete,
        kAddLine,
        kAddCircle,
        kAddArc,
        kAddEllipse,
        kAddPoint,
        kAddMText,
        kAddText,

        kSetText,
        kSetAttrib,
        kTransformEntity,

        kSetLayer,
        kSetLayerFlags,
        kSetGeometry,
        kSetTableCell,
        kAddSolid,
        kAddPolyline,
        kAddLeader,
        kAddSpline,
        kAddTolerance,
        kAddHatchSolid,
        kAddHatchPattern,
        kAddHatchPatternRings,
        kAddDimension,
        kAddBlockReference,
        kAddBlockDefinition,
        kSetTableRowCount,
        kAddTableEmptyRows,
        kRemoveTableRowsAt,
        kAddTableEmptyColumns,
        kTransplantTable,
        kAddTableClone,
        kFitView,
        kAddLayout,
        kRenameLayout,
        kDeleteLayout,

        kSetColor,
        kSetLinetype,
        kSetLineWeight,
        kSetDimStyle,
        kSetTextStyle,
        kSetTableStyle,
        kSetLayerColor,
        kSetLayerLinetype,
        kAddLayer,

        kRenameLayer,
        kRenameTextStyle,
        kRenameDimStyle,
        kRenameTableStyle,
        kRenameBlock,
        kRenameLinetype,

        kDeleteLayer,
        kDeleteBlock,
    };

    Kind kind = Kind::kDelete;

    std::uint64_t target = 0;

    double x1 = 0.0, y1 = 0.0, z1 = 0.0;
    double x2 = 0.0, y2 = 0.0, z2 = 0.0;
    double radius = 0.0;
    double start_angle = 0.0;
    double end_angle = 0.0;
    double axis_ratio = 1.0;
    bool mirrored = false;
    double elevation = 0.0;
    std::string text;
    double height = 0.0;
    double rotation = 0.0;
    std::int16_t attachment = 1;
    double rect_width = 0.0;
    std::int16_t halign = 0;
    std::int16_t valign = 0;
    double align_x = 0.0, align_y = 0.0;

    bool has_align = false;
    double width_factor = 1.0;
    double oblique = 0.0;
    std::int16_t color = 0;

    std::uint64_t at_handle = 0;

    std::string layer_name;

    bool has_rect_width = false;
    double x3 = 0.0, y3 = 0.0;
    double x4 = 0.0, y4 = 0.0;
    std::vector<double> poly_xs;
    std::vector<double> poly_ys;
    bool arrowhead_on = true;
    bool closed = true;
    double constant_width = 0.0;
    std::vector<double> bulges;
    std::vector<double> start_widths;
    std::vector<double> end_widths;

    bool has_text = false;

    std::string tag;
    bool has_tag = false;

    std::int16_t attrib_flags = 0;
    std::int16_t attrib_lock_position = 0;

    bool has_transform = false;
    double m11 = 1.0, m12 = 0.0, m21 = 0.0, m22 = 1.0;
    double ox = 0.0, oy = 0.0;

    bool locked = false;

    std::int16_t attr_color = -1;

    std::int16_t line_weight_raw = -1;

    std::string linetype_name;

    std::string style_name;

    bool has_locked = false;
    bool has_on = false;
    bool on = true;
    bool has_frozen = false;
    bool frozen = false;

    int table_row = -1;
    int table_col = -1;

    int table_at = -1;
    int table_count = 0;

    std::string reference_path;

    std::uint64_t reference_table_handle = 0;

    int table_rows = 0;
    int table_cols = 0;

    bool flatten_decor = false;

    bool flatten_cell_text = false;

    std::vector<std::array<int, 4>> preserve_merges;

    bool tolerate_dangling_content = false;

    std::string dim_kind;

    double def_x = 0.0, def_y = 0.0;

    double text_x = 0.0, text_y = 0.0;

    double measurement = 0.0;

    double dim_rotation = std::numeric_limits<double>::quiet_NaN();

    double dim_text_rotation = std::numeric_limits<double>::quiet_NaN();

    std::vector<std::pair<std::int16_t, double>> style_overrides;

    std::vector<DimBlockItem> dim_block_items;

    int spline_degree = 0;

    std::vector<double> knots;

    std::vector<double> ctrl_z;

    std::vector<double> weights;

    double knot_tol = 0.0;
    double ctrl_tol = 0.0;

    std::string pattern_name;

    double pattern_angle = 0.0;
    double pattern_scale = 1.0;

    std::vector<HatchPatternLine> pattern_lines;

    double pixel_size = 0.0;

    bool has_seed = false;
    double seed_x = 0.0, seed_y = 0.0;

    std::vector<HatchRing> rings;

    double margin = 1.0;

    std::string layout_name;

    std::string new_layout_name;

    std::string rename_old_name;

    std::string rename_new_name;

    std::uint64_t block_header_handle = 0;

    double scale = 1.0;

    double nx = 0.0, ny = 0.0, nz = 1.0;

    std::string block_name;

    double base_x = 0.0, base_y = 0.0;

    std::vector<BlockDefItem> block_items;

    std::vector<BlockAttribItem> attribs;
};

inline constexpr std::int16_t kAddEntityDefaultLineWeight = 29;

struct FrameContext {
    std::uint64_t layer_handle = 0;
    std::uint64_t style_handle = 0;
    std::uint64_t owner_handle = 0;
    std::uint8_t entmode = 2;
    std::uint16_t color = 256;

    std::uint64_t dimstyle_handle = 0;
    std::uint64_t dimblock_handle = 0;

    std::uint64_t acad_appid_handle = 0;

    std::vector<std::uint64_t> insert_attrib_handles;
    std::uint64_t insert_seqend_handle = 0;

    std::uint8_t ltype_flags = 0;

    std::uint64_t ltype_handle = 0;

    std::int16_t line_weight_raw = kAddEntityDefaultLineWeight;
};

struct OpOutcome {
    enum class Status : std::uint8_t { kApplied, kRejected };
    std::size_t index = 0;
    std::string op_name;
    std::uint64_t handle = 0;
    Status status = Status::kRejected;
    std::string reason;
};

struct EditOpsReport {
    std::vector<OpOutcome> outcomes;

    struct Added {
        std::uint64_t handle = 0;
        std::int16_t type_code = 0;
        std::vector<std::uint8_t> frame;
    };
    std::vector<Added> added;
    std::vector<std::uint64_t> deleted;

    std::uint64_t next_handle = 0;
    [[nodiscard]] bool AllApplied() const noexcept {
        for (const auto& o : outcomes)
            if (o.status != OpOutcome::Status::kApplied) return false;
        return true;
    }
};

[[nodiscard]] std::optional<std::vector<std::uint8_t>> BuildEntityFrame(
    DwgVersion version, std::uint64_t handle, std::int16_t type_code, const EditOp& op,
    const FrameContext& ctx, std::string* why);

[[nodiscard]] const char* EditOpName(EditOp::Kind kind) noexcept;

struct BlockDefinitionFrames {
    std::uint64_t block_header_handle = 0;
    std::uint64_t block_begin_handle = 0;
    std::uint64_t block_end_handle = 0;
    std::vector<std::uint64_t> member_handles;

    std::vector<std::int16_t> member_type_codes;

    std::vector<std::vector<std::uint8_t>> frames;
};

[[nodiscard]] std::optional<BlockDefinitionFrames> BuildBlockDefinitionFrames(
    DwgVersion version, std::uint64_t first_handle, const EditOp& op,
    std::uint64_t control_handle, const FrameContext& ctx, std::string* why);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> PatchBlockControlAddEntry(
    const std::vector<std::uint8_t>& objects, const ObjectFrame& control_frame,
    DwgVersion version, std::uint64_t new_entry_handle, std::string* why);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> PatchBlockControlAddEntries(
    const std::vector<std::uint8_t>& objects, const ObjectFrame& control_frame,
    DwgVersion version, const std::vector<std::uint64_t>& new_entry_handles,
    std::string* why);

[[nodiscard]] std::int16_t DimensionTypeCode(const std::string& subtype) noexcept;

[[nodiscard]] bool IsDimensionTypeCode(std::int16_t type_code) noexcept;

[[nodiscard]] std::optional<std::vector<std::vector<std::uint8_t>>> BuildDimBlockFrames(
    DwgVersion version, std::uint64_t btr_handle, std::uint64_t begin_handle,
    std::uint64_t end_handle, std::uint64_t first_content_handle,
    const std::vector<DimBlockItem>& items, const FrameContext& ctx,
    std::uint64_t control_handle, std::string* why);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> PatchBlockControlAddEntry(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    std::uint64_t new_entry, std::string* why);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> PatchBlockControlAddEntries(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    const std::vector<std::uint64_t>& new_entries, std::string* why);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> PatchBlockHeaderAttachOwned(
    const std::vector<std::uint8_t>& objects, const ObjectFrame& header_frame,
    DwgVersion version, std::uint64_t new_owned_handle, std::string* why);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> PatchBlockHeaderAttachOwnedMulti(
    const std::vector<std::uint8_t>& objects, const ObjectFrame& header_frame,
    DwgVersion version, const std::vector<std::uint64_t>& new_owned_handles,
    std::string* why);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> PatchBlockHeaderRemoveOwned(
    const std::vector<std::uint8_t>& objects, const ObjectFrame& header_frame,
    DwgVersion version, const std::vector<std::uint64_t>& dropped_handles,
    std::string* why);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> PatchBlockHeaderRetargetOwned(
    const std::vector<std::uint8_t>& objects, const ObjectFrame& header_frame,
    DwgVersion version, const std::vector<std::uint64_t>& dropped_handles,
    const std::vector<std::uint64_t>& added_handles, std::string* why);

struct BlockChainHead {
    std::uint64_t first_entity = 0;
    std::uint64_t last_entity = 0;
    std::int64_t first_bit = 0;
    int first_bits = 0;
    std::int64_t last_bit = 0;
    int last_bits = 0;
};

[[nodiscard]] std::optional<BlockChainHead> TryReadBlockChainHead(
    const std::vector<std::uint8_t>& objects, const ObjectFrame& header_frame,
    DwgVersion version, std::string* why);

struct EntityChainLinks {
    bool has_links = false;
    std::uint64_t prev_entity = 0;
    std::uint64_t next_entity = 0;
    std::uint64_t owner_entity = 0;
    std::uint8_t ent_mode = 0;
    std::int64_t prev_bit = -1;
    int prev_bits = 0;
    std::int64_t next_bit = -1;
    int next_bits = 0;
};

[[nodiscard]] std::optional<EntityChainLinks> TryReadEntityChainLinks(
    const std::vector<std::uint8_t>& objects, const ObjectFrame& frame,
    DwgVersion version, std::string* why);

[[nodiscard]] std::optional<EntityChainLinks> TryReadEntityChainLinks(
    std::span<const std::uint8_t> objects, const ObjectFrame& frame,
    DwgVersion version, std::string* why);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> PatchBlockChainHead(
    const std::vector<std::uint8_t>& objects, const ObjectFrame& header_frame,
    DwgVersion version, std::uint64_t new_first, std::uint64_t new_last,
    std::string* why);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> PatchEntityChainLinks(
    const std::vector<std::uint8_t>& frame_bytes, std::uint64_t own_handle,
    DwgVersion version, const std::optional<std::uint64_t>& new_prev,
    const std::optional<std::uint64_t>& new_next, std::string* why);

[[nodiscard]] std::vector<std::uint8_t> BuildDstyleEedPayload(
    const std::vector<std::pair<std::int16_t, double>>& overrides);

[[nodiscard]] std::vector<std::pair<std::int16_t, double>> DecodeDstyleEedPayload(
    const std::vector<std::uint8_t>& payload);

[[nodiscard]] std::vector<std::pair<std::int16_t, std::uint64_t>>
DecodeDstyleEedHandleOverrides(const std::vector<std::uint8_t>& payload);

}
