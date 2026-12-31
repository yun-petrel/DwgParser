#include "edit_ops_apply_internal.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>

#include "dwg/core/compression/crc.hpp"
#include "dwg/core/document.hpp"
#include "dwg/core/model/entities/mtext.hpp"
#include "dwg/core/model/entities/symbol_tables.hpp"
#include "dwg/core/model/entities/table.hpp"
#include "dwg/core/model/entities/text.hpp"
#include "dwg/core/objects/entity_attr_edit.hpp"
#include "dwg/core/objects/entity_layer_edit.hpp"
#include "dwg/core/objects/handle_map.hpp"
#include "dwg/core/objects/object_frame.hpp"
#include "dwg/core/version.hpp"
#include "utf8_path.hpp"
#include "write_export_internal.hpp"

#include "dwg/core/objects/dimstyle_scale_frame.hpp"

namespace dwg::api {

namespace core = dwg::core;

namespace {

bool AttrAsciiIEqual(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const unsigned char ca = static_cast<unsigned char>(a[i]);
        const unsigned char cb = static_cast<unsigned char>(b[i]);
        if (std::tolower(ca) != std::tolower(cb)) return false;
    }
    return true;
}

bool AttrLookupNameCI(const std::map<std::string, std::uint64_t>& table, const std::string& name,
                      std::uint64_t* out) {
    const auto exact = table.find(name);
    if (exact != table.end()) {
        *out = exact->second;
        return true;
    }
    for (const auto& [key, value] : table) {
        if (AttrAsciiIEqual(key, name)) {
            *out = value;
            return true;
        }
    }
    return false;
}

}

std::string ResolveAddEntityAttrs(const core::objects::EditOp& op,
                                  const std::map<std::string, std::uint64_t>& ltype_by_name,
                                  core::objects::FrameContext* ctx) {

    if (!op.linetype_name.empty()) {
        const std::string& name = op.linetype_name;
        if (AttrAsciiIEqual(name, "ByLayer")) {
            ctx->ltype_flags = 0;
            ctx->ltype_handle = 0;
        } else if (AttrAsciiIEqual(name, "ByBlock")) {
            ctx->ltype_flags = 1;
            ctx->ltype_handle = 0;
        } else if (AttrAsciiIEqual(name, "Continuous")) {
            ctx->ltype_flags = 2;
            ctx->ltype_handle = 0;
        } else {
            std::uint64_t lt = 0;
            if (!AttrLookupNameCI(ltype_by_name, name, &lt)) {
                return "线型名「" + name + "」不在本图 LTYPE 表";
            }
            ctx->ltype_flags = 3;
            ctx->ltype_handle = lt;
        }
    }

    if (op.line_weight_raw >= 0) {
        const int lw = op.line_weight_raw;
        if (!((lw >= 0 && lw <= 23) || lw == 29 || lw == 30 || lw == 31)) {
            return "lineweight 须为 0..23（0.00..2.11mm）或 29=ByLayer / 30=ByBlock / 31=Default 的整数";
        }
        ctx->line_weight_raw = static_cast<std::int16_t>(lw);
    }
    return {};
}

using path_io::ReadWhole;
using path_io::WriteWhole;

OpFlags ClassifyOps(const std::vector<EditOp>& ops, std::vector<OpOutcome>* outcomes) {

    using kinds = core::objects::EditOp::Kind;
    OpFlags f;
    for (std::size_t i = 0; i < ops.size(); ++i) {
        const core::objects::EditOp core_op = ToCore(ops[i]);
        OpOutcome o;
        o.index = i;
        o.op_name = core::objects::EditOpName(core_op.kind);
        o.status = OpOutcome::Status::kApplied;
        o.applied = true;
        switch (core_op.kind) {
            case kinds::kDelete:
            case kinds::kAddLine:
            case kinds::kAddCircle:
            case kinds::kAddArc:
            case kinds::kAddEllipse:
            case kinds::kAddPoint:
            case kinds::kAddMText:
            case kinds::kAddText:
            case kinds::kAddSolid:
            case kinds::kAddLeader:
            case kinds::kAddPolyline:
            case kinds::kAddTolerance:
            case kinds::kAddDimension:
            case kinds::kAddSpline:
            case kinds::kAddHatchSolid:
            case kinds::kAddHatchPattern:
            case kinds::kAddHatchPatternRings:
                f.has_structural = true;
                break;
            case kinds::kAddBlockReference:
            case kinds::kAddBlockDefinition:
                f.has_structural = true;
                break;
            case kinds::kSetText:
            case kinds::kSetAttrib:
            case kinds::kTransformEntity:
            case kinds::kSetTableCell:
                f.has_value = true;
                break;
            case kinds::kSetLayer:
            case kinds::kSetLayerFlags:
            case kinds::kSetLayerColor:
            case kinds::kSetLayerLinetype:
                f.has_layer = true;
                break;
            case kinds::kSetColor:
            case kinds::kSetLinetype:
            case kinds::kSetLineWeight:
            case kinds::kSetDimStyle:
            case kinds::kSetTextStyle:
            case kinds::kSetTableStyle:
                f.has_attr = true;
                break;

            case kinds::kRenameLayer:
            case kinds::kRenameTextStyle:
            case kinds::kRenameDimStyle:
            case kinds::kRenameTableStyle:
            case kinds::kRenameBlock:
            case kinds::kRenameLinetype:
                f.has_rename = true;
                break;
            case kinds::kAddLayer:
                f.has_add_layer = true;
                break;
            case kinds::kDeleteLayer:
                f.has_delete_layer = true;
                break;
            case kinds::kDeleteBlock:
                f.has_delete_block = true;
                break;
            case kinds::kTransplantTable:
                f.has_transplant = true;
                break;
            case kinds::kAddTableClone:
                f.has_table_clone = true;
                break;
            case kinds::kSetTableRowCount:
                f.has_table_shrink = true;
                break;
            case kinds::kRemoveTableRowsAt:
                f.has_table_row_remove = true;
                break;
            case kinds::kAddTableEmptyRows:
                f.has_table_row_insert = true;
                break;
            case kinds::kAddTableEmptyColumns:
                f.has_table_col_insert = true;
                break;
            case kinds::kFitView:
                f.has_view_fit = true;
                break;
            case kinds::kRenameLayout:
                f.has_layout_rename = true;
                break;
            case kinds::kAddLayout:
                f.has_layout_add = true;
                break;
            case kinds::kDeleteLayout:
                f.has_layout_delete = true;
                break;
            default:
                f.any_unsupported = true;
                o.status = OpOutcome::Status::kRejected;
                o.applied = false;
                o.reason = "operator not yet supported";
                break;
        }
        outcomes->push_back(std::move(o));
    }
    return f;
}

std::string RegisterValueOps(
    const std::vector<EditOp>& ops, std::vector<OpOutcome>* outcomes,
    core::DwgVersion version, core::objects::GeometryEditMap* edit_map,
    std::map<std::uint64_t, std::vector<std::size_t>>* value_op_indices,
    std::set<std::uint64_t>* transform_handles,
    std::map<std::uint64_t, double>* dimstyle_scale) {
    std::vector<EntityGeometryEdit> value_edits;
    std::map<std::uint64_t, std::size_t> value_index;
    const auto reject_at = [&](std::size_t i, std::uint64_t handle, std::string reason) {
        auto& o = (*outcomes)[i];
        o.status = OpOutcome::Status::kRejected;
        o.applied = false;
        o.handle = handle;
        o.reason = std::move(reason);
    };
    for (std::size_t i = 0; i < ops.size(); ++i) {
        const core::objects::EditOp core_op = ToCore(ops[i]);
        const bool is_value =
            core_op.kind == core::objects::EditOp::Kind::kSetText ||
            core_op.kind == core::objects::EditOp::Kind::kSetAttrib ||
            core_op.kind == core::objects::EditOp::Kind::kTransformEntity ||
            core_op.kind == core::objects::EditOp::Kind::kSetTableCell;
        if (!is_value) continue;
        std::size_t idx = 0;
        const auto it = value_index.find(core_op.target);
        if (it != value_index.end()) {
            idx = it->second;
        } else {
            EntityGeometryEdit e;
            e.handle = core_op.target;
            value_edits.push_back(std::move(e));
            idx = value_edits.size() - 1;
            value_index.emplace(core_op.target, idx);
        }
        (*value_op_indices)[core_op.target].push_back(i);
        auto& e = value_edits[idx];
        switch (core_op.kind) {
            case core::objects::EditOp::Kind::kSetText:
                e.strings["text"] = core_op.text;
                break;
            case core::objects::EditOp::Kind::kSetTableCell:
                if (core_op.table_row < 0 || core_op.table_col < 0) {
                    reject_at(i, core_op.target, "setTableCell 缺 row/col（0 起整数）");
                    continue;
                }
                e.strings["cell_text." + std::to_string(core_op.table_row) + "." +
                          std::to_string(core_op.table_col)] = core_op.text;
                break;
            case core::objects::EditOp::Kind::kSetAttrib:
                if (core_op.has_text) e.strings["text"] = core_op.text;
                if (core_op.has_tag) e.strings["tag"] = core_op.tag;
                break;
            case core::objects::EditOp::Kind::kTransformEntity: {
                const double det = core_op.m11 * core_op.m22 - core_op.m12 * core_op.m21;
                const double mag = std::max({1.0, std::fabs(core_op.m11),
                                             std::fabs(core_op.m12), std::fabs(core_op.m21),
                                             std::fabs(core_op.m22)});
                bool bad = std::fabs(core_op.m11 - core_op.m22) > 1e-9 * mag ||
                           std::fabs(core_op.m12 + core_op.m21) > 1e-9 * mag || det <= 0.0;
                const double k = std::sqrt(std::fabs(det));
                const double theta = std::atan2(core_op.m21, core_op.m11);
                if (!bad && std::fabs(k - 1.0) <= 1e-12 && std::fabs(theta) <= 1e-12 &&
                    std::fabs(core_op.ox) <= 1e-12 && std::fabs(core_op.oy) <= 1e-12) {
                    bad = true;
                }
                if (bad) {
                    reject_at(i, core_op.target,
                              "transformEntity 仅接受非恒等相似变换"
                              "（m11==m22、m12==−m21、det>0）");
                    continue;
                }
                if (transform_handles->count(core_op.target) != 0) {
                    reject_at(i, core_op.target,
                              "transformEntity 与同柄前一枚逐帧互斥（须分单）");
                    continue;
                }
                transform_handles->insert(core_op.target);
                e.has_transform = true;
                e.transform_m11 = core_op.m11;

                dimstyle_scale->emplace(core_op.target, core_op.m11);
                e.transform_m12 = core_op.m12;
                e.transform_m21 = core_op.m21;
                e.transform_m22 = core_op.m22;
                e.transform_ox = core_op.ox;
                e.transform_oy = core_op.oy;
                break;
            }
            default: break;
        }
    }
    for (const auto& o : *outcomes) {
        if (o.status == OpOutcome::Status::kRejected) {
            return "操作单被拒（第 " + std::to_string(o.index + 1) + " 枚 " + o.op_name +
                   "：" + o.reason + "）；整单未落盘";
        }
    }
    std::erase_if(value_edits, [](const EntityGeometryEdit& e) {
        return e.scalars.empty() && e.strings.empty() && e.vertex_ops.empty() &&
               !e.has_transform;
    });
    std::string map_error;
    auto map = BuildGeometryEditMap(value_edits, version, &map_error);
    if (!map.has_value()) return map_error;
    *edit_map = std::move(*map);
    return {};
}

core::objects::EditOp ToCore(const EditOp& op) {
    core::objects::EditOp c;
    using K = EditOp::Kind;
    switch (op.kind) {
        case K::kDelete: c.kind = core::objects::EditOp::Kind::kDelete; break;
        case K::kAddLine: c.kind = core::objects::EditOp::Kind::kAddLine; break;
        case K::kAddCircle: c.kind = core::objects::EditOp::Kind::kAddCircle; break;
        case K::kAddArc: c.kind = core::objects::EditOp::Kind::kAddArc; break;
        case K::kAddEllipse: c.kind = core::objects::EditOp::Kind::kAddEllipse; break;
        case K::kAddPoint: c.kind = core::objects::EditOp::Kind::kAddPoint; break;
        case K::kAddMText: c.kind = core::objects::EditOp::Kind::kAddMText; break;
        case K::kAddText: c.kind = core::objects::EditOp::Kind::kAddText; break;
        case K::kSetText: c.kind = core::objects::EditOp::Kind::kSetText; break;
        case K::kSetAttrib: c.kind = core::objects::EditOp::Kind::kSetAttrib; break;
        case K::kTransformEntity: c.kind = core::objects::EditOp::Kind::kTransformEntity; break;
        case K::kSetLayer: c.kind = core::objects::EditOp::Kind::kSetLayer; break;
        case K::kSetLayerFlags: c.kind = core::objects::EditOp::Kind::kSetLayerFlags; break;
        case K::kSetGeometry: c.kind = core::objects::EditOp::Kind::kSetGeometry; break;
        case K::kSetTableCell: c.kind = core::objects::EditOp::Kind::kSetTableCell; break;
        case K::kAddSolid: c.kind = core::objects::EditOp::Kind::kAddSolid; break;
        case K::kAddPolyline: c.kind = core::objects::EditOp::Kind::kAddPolyline; break;
        case K::kAddLeader: c.kind = core::objects::EditOp::Kind::kAddLeader; break;
        case K::kAddSpline: c.kind = core::objects::EditOp::Kind::kAddSpline; break;
        case K::kAddTolerance: c.kind = core::objects::EditOp::Kind::kAddTolerance; break;
        case K::kAddHatchSolid: c.kind = core::objects::EditOp::Kind::kAddHatchSolid; break;
        case K::kAddHatchPattern: c.kind = core::objects::EditOp::Kind::kAddHatchPattern; break;
        case K::kAddHatchPatternRings:
            c.kind = core::objects::EditOp::Kind::kAddHatchPatternRings;
            break;
        case K::kAddDimension: c.kind = core::objects::EditOp::Kind::kAddDimension; break;
        case K::kAddBlockReference:
            c.kind = core::objects::EditOp::Kind::kAddBlockReference;
            break;
        case K::kAddBlockDefinition:
            c.kind = core::objects::EditOp::Kind::kAddBlockDefinition;
            break;
        case K::kSetTableRowCount: c.kind = core::objects::EditOp::Kind::kSetTableRowCount; break;
        case K::kAddTableEmptyRows: c.kind = core::objects::EditOp::Kind::kAddTableEmptyRows; break;
        case K::kRemoveTableRowsAt:
            c.kind = core::objects::EditOp::Kind::kRemoveTableRowsAt;
            break;
        case K::kAddTableEmptyColumns:
            c.kind = core::objects::EditOp::Kind::kAddTableEmptyColumns;
            break;
        case K::kTransplantTable: c.kind = core::objects::EditOp::Kind::kTransplantTable; break;
        case K::kAddTableClone: c.kind = core::objects::EditOp::Kind::kAddTableClone; break;
        case K::kFitView: c.kind = core::objects::EditOp::Kind::kFitView; break;
        case K::kAddLayout: c.kind = core::objects::EditOp::Kind::kAddLayout; break;
        case K::kRenameLayout: c.kind = core::objects::EditOp::Kind::kRenameLayout; break;
        case K::kDeleteLayout: c.kind = core::objects::EditOp::Kind::kDeleteLayout; break;

        case K::kSetColor: c.kind = core::objects::EditOp::Kind::kSetColor; break;
        case K::kSetLinetype: c.kind = core::objects::EditOp::Kind::kSetLinetype; break;
        case K::kSetLineWeight: c.kind = core::objects::EditOp::Kind::kSetLineWeight; break;
        case K::kSetDimStyle: c.kind = core::objects::EditOp::Kind::kSetDimStyle; break;
        case K::kSetTextStyle: c.kind = core::objects::EditOp::Kind::kSetTextStyle; break;
        case K::kSetTableStyle: c.kind = core::objects::EditOp::Kind::kSetTableStyle; break;
        case K::kSetLayerColor: c.kind = core::objects::EditOp::Kind::kSetLayerColor; break;
        case K::kSetLayerLinetype:
            c.kind = core::objects::EditOp::Kind::kSetLayerLinetype;
            break;
        case K::kAddLayer: c.kind = core::objects::EditOp::Kind::kAddLayer; break;

        case K::kRenameLayer:
            c.kind = core::objects::EditOp::Kind::kRenameLayer;
            break;
        case K::kRenameTextStyle:
            c.kind = core::objects::EditOp::Kind::kRenameTextStyle;
            break;
        case K::kRenameDimStyle:
            c.kind = core::objects::EditOp::Kind::kRenameDimStyle;
            break;
        case K::kRenameTableStyle:
            c.kind = core::objects::EditOp::Kind::kRenameTableStyle;
            break;
        case K::kRenameBlock:
            c.kind = core::objects::EditOp::Kind::kRenameBlock;
            break;
        case K::kRenameLinetype:
            c.kind = core::objects::EditOp::Kind::kRenameLinetype;
            break;
        case K::kDeleteLayer: c.kind = core::objects::EditOp::Kind::kDeleteLayer; break;
        case K::kDeleteBlock: c.kind = core::objects::EditOp::Kind::kDeleteBlock; break;
    }
    c.target = op.target;
    c.x1 = op.x1; c.y1 = op.y1; c.z1 = op.z1;
    c.x2 = op.x2; c.y2 = op.y2; c.z2 = op.z2;
    c.radius = op.radius;
    c.start_angle = op.start_angle;
    c.end_angle = op.end_angle;
    c.axis_ratio = op.axis_ratio;
    c.mirrored = op.mirrored;
    c.text = op.text;
    c.height = op.height;
    c.rotation = op.rotation;
    c.attachment = op.attachment;
    c.has_rect_width = op.has_rect_width;
    c.rect_width = op.rect_width;
    c.halign = op.halign;
    c.valign = op.valign;
    c.align_x = op.align_x;
    c.align_y = op.align_y;
    c.has_align = op.has_align;
    c.width_factor = op.width_factor;
    c.oblique = op.oblique;
    c.elevation = op.elevation;
    c.color = op.color;
    c.at_handle = op.at_handle;
    c.layer_name = op.layer_name;

    c.line_weight_raw = op.line_weight_raw;
    c.linetype_name = op.linetype_name;
    c.x3 = op.x3; c.y3 = op.y3;
    c.x4 = op.x4; c.y4 = op.y4;
    c.poly_xs = op.poly_xs;
    c.poly_ys = op.poly_ys;
    c.arrowhead_on = op.arrowhead_on;
    c.closed = op.closed;
    c.constant_width = op.constant_width;
    c.bulges = op.bulges;
    c.start_widths = op.start_widths;
    c.end_widths = op.end_widths;

    c.has_text = op.has_text;
    c.tag = op.tag;
    c.has_tag = op.has_tag;
    c.has_transform = op.has_transform;
    c.m11 = op.m11; c.m12 = op.m12; c.m21 = op.m21; c.m22 = op.m22;
    c.ox = op.ox; c.oy = op.oy;
    c.locked = op.locked;
    c.table_row = op.table_row;
    c.table_col = op.table_col;
    c.table_at = op.table_at;
    c.table_count = op.table_count;

    c.reference_path = op.reference_path;
    c.reference_table_handle = op.reference_table_handle;
    c.table_rows = op.table_rows;
    c.table_cols = op.table_cols;
    c.flatten_decor = op.flatten_decor;
    c.flatten_cell_text = op.flatten_cell_text;
    c.preserve_merges = op.preserve_merges;
    c.tolerate_dangling_content = op.tolerate_dangling_content;

    c.dim_kind = op.dim_kind;
    c.def_x = op.def_x;
    c.def_y = op.def_y;
    c.text_x = op.text_x;
    c.text_y = op.text_y;
    c.measurement = op.measurement;
    c.dim_rotation = op.dim_rotation;
    c.dim_text_rotation = op.dim_text_rotation;
    c.style_overrides = op.style_overrides;

    c.dim_block_items.reserve(op.dim_block_items.size());
    for (const auto& it : op.dim_block_items) {
        core::objects::DimBlockItem ci;
        switch (it.type) {
            case DimBlockItem::Type::kLine: ci.type = core::objects::DimBlockItem::Type::kLine; break;
            case DimBlockItem::Type::kSolid: ci.type = core::objects::DimBlockItem::Type::kSolid; break;
            case DimBlockItem::Type::kText: ci.type = core::objects::DimBlockItem::Type::kText; break;
        }
        ci.x1 = it.x1;
        ci.y1 = it.y1;
        ci.x2 = it.x2;
        ci.y2 = it.y2;
        ci.x3 = it.x3;
        ci.y3 = it.y3;
        ci.text = it.text;
        ci.height = it.height;
        ci.rotation = it.rotation;
        c.dim_block_items.push_back(std::move(ci));
    }

    c.attribs.reserve(op.attribs.size());
    for (const auto& it : op.attribs) {
        core::objects::BlockAttribItem ci;
        ci.tag = it.tag;
        ci.value = it.value;
        ci.x = it.x;
        ci.y = it.y;
        ci.height = it.height;
        ci.rotation = it.rotation;
        ci.halign = it.halign;
        ci.valign = it.valign;

        ci.width_factor = it.width_factor;
        ci.align_x = it.align_x;
        ci.align_y = it.align_y;
        ci.flags = it.flags;
        ci.lock_position = it.lock_position;
        c.attribs.push_back(std::move(ci));
    }

    c.spline_degree = op.spline_degree;
    c.knots = op.knots;
    c.ctrl_z = op.ctrl_z;
    c.weights = op.weights;
    c.knot_tol = op.knot_tol;
    c.ctrl_tol = op.ctrl_tol;
    c.pattern_name = op.pattern_name;
    c.pattern_angle = op.pattern_angle;
    c.pattern_scale = op.pattern_scale;
    c.pixel_size = op.pixel_size;
    c.has_seed = op.has_seed;
    c.seed_x = op.seed_x;
    c.seed_y = op.seed_y;
    c.pattern_lines.reserve(op.pattern_lines.size());
    for (const auto& ln : op.pattern_lines) {
        core::objects::HatchPatternLine cl;
        cl.angle = ln.angle;
        cl.base_x = ln.base_x;
        cl.base_y = ln.base_y;
        cl.off_x = ln.off_x;
        cl.off_y = ln.off_y;
        cl.dashes = ln.dashes;
        c.pattern_lines.push_back(std::move(cl));
    }
    c.rings.reserve(op.rings.size());
    for (const auto& r : op.rings) {
        core::objects::HatchRing cr;
        cr.xs = r.xs;
        cr.ys = r.ys;
        cr.closed = r.closed;
        cr.bulges = r.bulges;
        c.rings.push_back(std::move(cr));
    }

    c.margin = op.margin;
    c.layout_name = op.layout_name;
    c.new_layout_name = op.new_layout_name;
    c.rename_old_name = op.rename_old_name;
    c.rename_new_name = op.rename_new_name;

    c.block_header_handle = op.block_header_handle;
    c.scale = op.scale;
    c.nx = op.nx;
    c.ny = op.ny;
    c.nz = op.nz;
    c.block_name = op.block_name;

    c.base_x = op.base_x;
    c.base_y = op.base_y;
    c.block_items.reserve(op.block_items.size());
    for (const auto& it : op.block_items) {
        core::objects::BlockDefItem ci;
        using BK = BlockDefItem::Kind;
        switch (it.kind) {
            case BK::kLine: ci.kind = core::objects::BlockDefItem::Kind::kLine; break;
            case BK::kCircle: ci.kind = core::objects::BlockDefItem::Kind::kCircle; break;
            case BK::kArc: ci.kind = core::objects::BlockDefItem::Kind::kArc; break;
            case BK::kText: ci.kind = core::objects::BlockDefItem::Kind::kText; break;
            case BK::kMText: ci.kind = core::objects::BlockDefItem::Kind::kMText; break;
        }
        ci.x1 = it.x1; ci.y1 = it.y1;
        ci.x2 = it.x2; ci.y2 = it.y2;
        ci.radius = it.radius;
        ci.start_angle = it.start_angle;
        ci.end_angle = it.end_angle;
        ci.text = it.text;
        ci.height = it.height;
        ci.rotation = it.rotation;
        c.block_items.push_back(std::move(ci));
    }
    return c;
}

std::int16_t TypeCodeOf(EditOp::Kind kind) {
    switch (kind) {
        case EditOp::Kind::kAddLine: return kTypeLine;
        case EditOp::Kind::kAddCircle: return kTypeCircle;
        case EditOp::Kind::kAddArc: return kTypeArc;
        case EditOp::Kind::kAddEllipse: return kTypeEllipse;
        case EditOp::Kind::kAddPoint: return kTypePoint;
        case EditOp::Kind::kAddMText: return kTypeMText;
        case EditOp::Kind::kAddText: return kTypeText;
        case EditOp::Kind::kAddSolid: return kTypeSolid;
        case EditOp::Kind::kAddLeader: return kTypeLeader;
        case EditOp::Kind::kAddTolerance: return kTypeTolerance;
        case EditOp::Kind::kAddPolyline: return kTypeLwPolyline;
        case EditOp::Kind::kAddSpline: return kTypeSpline;
        case EditOp::Kind::kAddHatchSolid: return kTypeHatch;
        case EditOp::Kind::kAddHatchPattern: return kTypeHatch;
        case EditOp::Kind::kAddHatchPatternRings: return kTypeHatch;
        case EditOp::Kind::kAddBlockReference: return kTypeInsert;
        default: return 0;
    }
}

std::string TableCellRejectReason(const core::Document& doc, const EditOp& op) {
    const core::Table* table_entity = nullptr;
    bool in_stream = false;
    for (const auto& e : doc.Entities()) {
        if (e == nullptr) continue;
        if (e->HandleId() == op.target) {
            in_stream = true;
            table_entity = dynamic_cast<const core::Table*>(e.get());
            break;
        }
    }
    if (!in_stream) return "句柄不在本图对象流";
    if (table_entity == nullptr)
        return "射程外：setTableCell 只接 ACAD_TABLE(530)，句柄不是本图表实体";
    if (op.table_row < 0 || op.table_col < 0)
        return "setTableCell 缺 row/col（0 起整数）";
    if (op.table_row >= table_entity->Rows() || op.table_col >= table_entity->Columns())
        return "射程外：格 (" + std::to_string(op.table_row) + "," +
               std::to_string(op.table_col) + ") 越出网格 " +
               std::to_string(table_entity->Rows()) + "×" + std::to_string(table_entity->Columns());
    const std::size_t idx = static_cast<std::size_t>(op.table_row) *
                                static_cast<std::size_t>(table_entity->Columns()) +
                            static_cast<std::size_t>(op.table_col);
    const auto& cells = table_entity->Cells();
    if (idx >= cells.size() || cells[idx].type != 1)
        return "射程外：格 (" + std::to_string(op.table_row) + "," +
               std::to_string(op.table_col) +
               ") 不是文字格（块格/空格改文字属格类型转换，不在本刀射程）";
    return {};
}

std::string MergeReplacementFrames(
    const std::map<std::uint64_t, std::vector<std::uint8_t>>& first, const char* first_label,
    const std::map<std::uint64_t, std::vector<std::uint8_t>>& second, const char* second_label,
    const std::vector<core::objects::ObjectFrame>& frames,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* value_frames,
    std::vector<ValueShift>* value_shifts) {
    const auto hex64 = [](std::uint64_t v) {
        static const char* kD = "0123456789ABCDEF";
        std::string s;
        do {
            s.insert(s.begin(), kD[v & 0xF]);
            v >>= 4;
        } while (v != 0);
        return s;
    };
    std::map<std::uint64_t, std::size_t> frame_index;
    for (std::size_t i = 0; i < frames.size(); ++i) frame_index.emplace(frames[i].Handle(), i);
    const auto merge_one = [&](const std::map<std::uint64_t, std::vector<std::uint8_t>>& batch,
                               const char* label) -> std::string {
        for (auto& [h, bytes] : batch) {
            if (value_frames->count(h) != 0) {
                return std::string(label) + " 落点句柄 0x" + hex64(h) +
                       " 与值级/移植帧通道撞账（预判面漏裁）";
            }
            const auto fit = frame_index.find(h);
            if (fit == frame_index.end()) {
                return std::string(label) + " 落点句柄 0x" + hex64(h) +
                       " 不在本图对象流（走查与预判面不一致）";
            }
            const auto& f = frames[fit->second];
            const std::uint64_t old_end = static_cast<std::uint64_t>(f.BodyEnd()) + 2;
            value_shifts->push_back({old_end,
                                     static_cast<std::int64_t>(bytes.size()) -
                                         static_cast<std::int64_t>(old_end - f.MsStart())});
            (*value_frames)[h] = std::move(bytes);
        }
        return {};
    };
    std::string why = merge_one(first, first_label);
    if (why.empty()) why = merge_one(second, second_label);
    return why;
}

void ResolveDonorContext(
    const core::Document& doc, core::objects::FrameContext* ctx,
    std::map<std::string, std::uint64_t>* layer_by_name,
    std::set<std::uint64_t>* layer_record_handles, std::uint64_t* block_control_handle,
    BlockHeaderIndex* block_index) {

    for (const auto& e : doc.Entities()) {
        if (!e) continue;
        if (ctx->layer_handle == 0 && e->LayerHandle() != 0) ctx->layer_handle = e->LayerHandle();
        if (ctx->style_handle == 0) {
            const auto et = e->Type();
            if (et == core::EntityType::kText || et == core::EntityType::kAttrib ||
                et == core::EntityType::kAttDef) {
                ctx->style_handle = static_cast<const core::TextBase&>(*e).StyleHandle();
            } else if (et == core::EntityType::kMText) {
                ctx->style_handle = static_cast<const core::MText&>(*e).StyleHandle();
            }
        }
        if (ctx->layer_handle != 0 && ctx->style_handle != 0) break;
    }

    for (const auto& t : doc.TableObjects()) {
        if (const auto* lr = dynamic_cast<const core::LayerRecordObject*>(t.get())) {
            layer_by_name->emplace(lr->Name(), lr->HandleId());
            layer_record_handles->insert(lr->HandleId());
        }
    }

    for (const auto& t : doc.TableObjects()) {
        if (dynamic_cast<const core::DimStyleRecordObject*>(t.get()) != nullptr) {
            ctx->dimstyle_handle = t->HandleId();
            break;
        }
    }

    const auto dim_anchors = ResolveDimHostAnchors(doc);
    ctx->acad_appid_handle = dim_anchors.acad_appid_handle;
    *block_control_handle = dim_anchors.block_control_handle;
    *block_index = CollectBlockHeaders(doc);
}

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
    std::vector<ValueShift>* value_shifts) {
    if (edit_map.empty() && layer_edits.empty() && layer_record_ops.empty() &&
        attr_plan.empty())
        return "";
    bool value_failed = false;
    const auto mark_unapplied =
        [&](const std::map<std::uint64_t, std::vector<std::size_t>>& idx_map,
            std::uint64_t handle, const std::string& why) {
            const auto iit = idx_map.find(handle);
            if (iit == idx_map.end()) return;
            for (const auto idx : iit->second) {
                (*outcomes)[idx].status = OpOutcome::Status::kUnapplied;
                (*outcomes)[idx].applied = false;
                (*outcomes)[idx].reason = why;
            }
        };
    for (const auto& f : frames) {
        const std::uint64_t h = f.Handle();
        const auto it = edit_map.find(h);
        const auto lit = layer_edits.find(h);
        const auto lrit = layer_record_ops.find(h);
        const auto ait = attr_plan.find(h);
        const bool has_value = it != edit_map.end();
        const bool has_layer_slot = lit != layer_edits.end();
        const bool has_layer_rec = lrit != layer_record_ops.end();
        const bool has_attr = ait != attr_plan.end();
        if (!has_value && !has_layer_slot && !has_layer_rec && !has_attr) continue;
        std::optional<std::vector<std::uint8_t>> out;
        bool failed = false;
        std::string fail_why;
        if (has_value) {

            if (f.TypeCode() == core::kDimStyleRecordTypeCode) {
                const auto ks = dimstyle_scale.find(h);
                if (ks == dimstyle_scale.end()) {
                    failed = true;
                    fail_why = "DIMSTYLE 帧见值级刀但无缩放登记（内部矛盾）";
                } else {
                    std::string dwhy;
                    auto scaled = core::objects::PatchDimStyleScaledFrame(
                        objects, f.MsStart(), version, ks->second, &dwhy);
                    if (!scaled) {
                        failed = true;
                        fail_why = "DIMSTYLE 缩放刀拒收：" + dwhy;
                    } else {
                        out = std::move(*scaled);
                    }
                }
            } else {
                auto re = core::objects::ReencodeEntityFrame(objects, f.MsStart(), version,
                                                             diags, &edit_map, &classes,
                                                             true);
                if (!re) {
                    failed = true;
                    fail_why =
                        "transformEntity 该族变换未接管（帧级未领用，C# Unapplied 同口径）";
                } else {
                    out = std::move(re->bytes);
                }
            }
            if (failed) mark_unapplied(value_op_indices, h, fail_why);
        }
        if (!failed && has_layer_slot) {
            std::string why;
            auto patched = core::objects::PatchEntityLayerFrame(objects, f.MsStart(), version,
                                                                lit->second, &why);
            if (!patched) {
                failed = true;
                fail_why = "层刀帧改写失败：" + why;
                mark_unapplied(layer_op_indices, h, fail_why);
            } else {
                out = std::move(*patched);
            }
        }
        if (!failed && has_layer_rec) {
            std::vector<std::uint8_t> cur(
                objects.begin() + static_cast<std::ptrdiff_t>(f.MsStart()),
                objects.begin() + static_cast<std::ptrdiff_t>(f.BodyEnd() + 2));
            for (const auto& lop : lrit->second) {
                core::objects::LayerRecordPatch patch;
                if (lop.field == edit_ops_detail::LayerRecordOp::Field::kFlags) {
                    patch.has_locked = lop.has_locked;
                    patch.locked = lop.locked;
                    patch.has_on = lop.has_on;
                    patch.on = lop.on;
                    patch.has_frozen = lop.has_frozen;
                    patch.frozen = lop.frozen;
                } else if (lop.field == edit_ops_detail::LayerRecordOp::Field::kColor) {
                    patch.has_color = true;
                    patch.color = static_cast<std::int16_t>(lop.color);
                } else {
                    patch.has_ltype = true;
                    patch.ltype_handle = lop.ltype_handle;
                }
                std::string why;
                auto patched = core::objects::PatchLayerRecordFrame(cur, 0, version, patch, &why);
                if (!patched) {
                    failed = true;
                    fail_why = "层记录帧改写失败：" + why;
                    break;
                }
                cur = std::move(*patched);
            }
            if (!failed) {
                out = std::move(cur);
            } else {
                mark_unapplied(layer_record_op_indices, h, fail_why);
            }
        }
        if (!failed && has_attr) {
            std::vector<std::uint8_t> cur;
            if (out) {
                cur = std::move(*out);
            } else {
                cur.assign(objects.begin() + static_cast<std::ptrdiff_t>(f.MsStart()),
                           objects.begin() + static_cast<std::ptrdiff_t>(f.BodyEnd() + 2));
            }
            for (const auto& ap : ait->second) {
                std::string why;
                std::optional<std::vector<std::uint8_t>> patched;
                using F = EntityAttrPlanOp::Field;
                switch (ap.field) {
                    case F::kColor:
                        patched = core::objects::PatchEntityColorFrame(cur, 0, version, ap.color,
                                                                       &why);
                        break;
                    case F::kLineWeight:
                        patched = core::objects::PatchEntityLineWeightFrame(
                            cur, 0, version, ap.line_weight_raw, &why);
                        break;
                    case F::kLinetype:
                        patched = core::objects::PatchEntityLinetypeFrame(
                            cur, 0, version, ap.ltype_flags, ap.target_handle, &why);
                        break;
                    case F::kDimStyle:
                        patched = core::objects::PatchEntityStyleHandleFrame(
                            cur, 0, version, core::objects::EntityStyleSlot::kDimStyle,
                            ap.target_handle, &why);
                        break;
                    case F::kTextStyle:
                        patched = core::objects::PatchEntityStyleHandleFrame(
                            cur, 0, version, core::objects::EntityStyleSlot::kTextStyle,
                            ap.target_handle, &why);
                        break;
                    case F::kTableStyle:
                        patched = core::objects::PatchEntityStyleHandleFrame(
                            cur, 0, version, core::objects::EntityStyleSlot::kTableStyle,
                            ap.target_handle, &why);
                        break;
                }
                if (!patched) {
                    failed = true;
                    fail_why = "属性/样式帧改写失败：" + why;
                    break;
                }
                cur = std::move(*patched);
            }
            if (!failed) {
                out = std::move(cur);
            } else {
                mark_unapplied(attr_plan_indices, h, fail_why);
            }
        }
        if (failed) {
            value_failed = true;
            continue;
        }
        if (!out) continue;
        const std::uint64_t old_end = static_cast<std::uint64_t>(f.BodyEnd()) + 2;
        value_frames->emplace(h, std::move(*out));
        value_shifts->push_back(
            {old_end, static_cast<std::int64_t>((*value_frames)[h].size()) -
                          static_cast<std::int64_t>(old_end - f.MsStart())});
    }
    if (value_failed) return "值级/属性/样式/层刀帧重编码失败；整单未落盘";
    return "";
}

}
