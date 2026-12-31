#include "commands.hpp"

#include <algorithm>
#include <optional>
#include <sstream>

#include "dwg/api/database.hpp"
#include "json_dimension_entities.hpp"

namespace dwg_cli {
namespace {

const char* CsKind(const std::string& type) {
    if (type == "Mline") return "MLine";
    if (type == "3dFace") return "Solid";
    return type.c_str();
}

bool IsInsertKind(const std::string& type) {
    return type == "Insert";
}

void NumArray2(std::ostringstream& os, double x, double y) {
    os << '[' << JsonNumber(x) << ", " << JsonNumber(y) << ']';
}

void NumArray3(std::ostringstream& os, double x, double y, double z) {
    os << '[' << JsonNumber(x) << ", " << JsonNumber(y) << ", " << JsonNumber(z) << ']';
}

void NumArray(std::ostringstream& os, const std::vector<double>& vs) {
    os << '[';
    for (std::size_t i = 0; i < vs.size(); ++i)
        os << JsonNumber(vs[i]) << (i + 1 < vs.size() ? ", " : "");
    os << ']';
}

void PointArray2(std::ostringstream& os, const std::vector<dwg::api::Point>& ps) {
    os << '[';
    for (std::size_t i = 0; i < ps.size(); ++i) {
        NumArray2(os, ps[i].x, ps[i].y);
        if (i + 1 < ps.size()) os << ", ";
    }
    os << ']';
}

void MLeaderColorSlot(std::ostringstream& os, const char* key,
                      const std::optional<dwg::api::EntityInfo::MLeaderColorInfo>& c) {
    if (!c.has_value()) return;
    const int method = c->rgb != 0 ? static_cast<int>(c->rgb >> 24)
                       : c->index == 256 ? 192
                       : c->index == 0 ? 193
                                       : 195;
    os << ", \"" << key << "\": {\"index\": " << c->index
       << ", \"rgb\": " << (c->rgb & 0x00FFFFFFu) << ", \"method\": " << method;
    if (!c->name.empty()) os << ", \"name\": \"" << JsonEscape(c->name) << '"';
    if (!c->book_name.empty()) os << ", \"book\": \"" << JsonEscape(c->book_name) << '"';
    os << '}';
}

void Point3Key(std::ostringstream& os, const char* key, const dwg::api::Point& p) {
    os << ", \"" << key << "\": ";
    NumArray3(os, p.x, p.y, p.z);
}

}

void WriteEntityJson(std::ostringstream& os, const dwg::api::EntityInfo& e) {
    const std::string kind = CsKind(e.type);
        os << "    {\"handle\": \"" << std::hex << e.handle << std::dec << std::nouppercase
           << "\", \"kind\": \"" << JsonEscape(kind) << '"'
           << ", \"color\": " << e.color_index;

        os << ", \"hasTrueColor\": " << (e.has_true_color ? "true" : "false");
        if (e.has_true_color) os << ", \"trueColor\": " << (e.true_color & 0x00FFFFFFu);
        os << ", \"entMode\": " << static_cast<int>(e.ent_mode)
           << ", \"owner\": \"" << std::hex << e.owner_handle << std::dec << std::nouppercase
           << "\", \"isErased\": " << (e.is_erased ? "true" : "false");

        if (e.line_weight_raw >= 0) os << ", \"lineWeightRaw\": " << e.line_weight_raw;
        else os << ", \"lineWeightRaw\": null";
        os << ", \"linetypeScale\": " << JsonNumber(e.linetype_scale)
           << ", \"layerHandle\": \"" << std::hex << e.layer_handle << std::dec << std::nouppercase
           << '"'
           << ", \"extrusionZ\": " << JsonNumber(e.extrusion_z)
           << ", \"thickness\": " << JsonNumber(e.thickness)
           << ", \"elevation\": " << JsonNumber(e.elevation);

        if (e.material_handle != 0)
            os << ", \"materialHandle\": \"" << std::hex << e.material_handle << std::dec
               << std::nouppercase << '"';
        if (!e.material_name.empty())
            os << ", \"materialName\": \"" << JsonEscape(e.material_name) << '"';
        if (e.plot_style_handle != 0)
            os << ", \"plotStyleHandle\": \"" << std::hex << e.plot_style_handle << std::dec
               << std::nouppercase << '"';
        if (!e.plot_style_name.empty())
            os << ", \"plotStyleName\": \"" << JsonEscape(e.plot_style_name) << '"';
        if (e.visual_style_handle != 0)
            os << ", \"visualStyleHandle\": \"" << std::hex << e.visual_style_handle << std::dec
               << std::nouppercase << '"';
        if (!e.visual_style_name.empty())
            os << ", \"visualStyleName\": \"" << JsonEscape(e.visual_style_name) << '"';

        const bool start_from_center = e.type == "Point" || e.type == "Insert" ||
                                       e.type == "Table" || e.type == "Text" ||
                                       e.type == "MText" || e.type == "Attrib" ||
                                       e.type == "AttDef" || e.type == "Dimension" ||
                                       e.type == "Tolerance";
        const bool start_from_vertices = e.type == "Hatch" || e.type == "Leader" ||
                                         e.type == "Spline" || e.type == "Mline";
        double sx = 0.0, sy = 0.0, sz = 0.0;
        if (e.type == "Line" || e.type == "Ellipse") {
            sx = e.start.x; sy = e.start.y; sz = e.start.z;
        } else if (start_from_center) {
            sx = e.center.x; sy = e.center.y; sz = e.center.z;
        } else if (start_from_vertices && !e.vertices.empty()) {
            sx = e.vertices.front().x; sy = e.vertices.front().y; sz = e.vertices.front().z;
        }
        os << ", \"start\": ";
        NumArray2(os, sx, sy);
        if (e.type == "Line") {
            os << ", \"end\": ";
            NumArray2(os, e.end.x, e.end.y);
            os << ", \"startZ\": " << JsonNumber(e.start.z)
               << ", \"endZ\": " << JsonNumber(e.end.z);
        } else {
            os << ", \"end\": [0, 0]"
               << ", \"startZ\": " << JsonNumber(sz) << ", \"endZ\": 0";
        }

        const bool has_center = e.type == "Circle" || e.type == "Arc" ||
                                e.type == "Ellipse" || e.type == "Viewport";
        os << ", \"center\": ";
        if (has_center) NumArray2(os, e.center.x, e.center.y);
        else os << "[0, 0]";
        os << ", \"radius\": " << JsonNumber(e.radius)
           << ", \"startAngle\": " << JsonNumber(e.start_angle)
           << ", \"endAngle\": " << JsonNumber(e.end_angle);

        os << ", \"text\": \""
           << JsonEscape(e.type == "Hatch" ? ""
                         : e.type == "Dimension" ? e.dim_user_text
                                                 : e.text)
           << '"';

        if (e.type == "Dimension") WriteDimensionDisplayTextKey(os, e);
        os << ", \"height\": " << JsonNumber(e.height)
           << ", \"rotation\": " << JsonNumber(e.rotation)
           << ", \"widthFactor\": " << JsonNumber(e.text_width_factor)
           << ", \"constantWidth\": " << JsonNumber(e.constant_width)
           << ", \"scaleX\": " << JsonNumber(e.scale_x)
           << ", \"scaleY\": " << JsonNumber(e.scale_y)
           << ", \"scaleZ\": " << JsonNumber(e.scale_z);
        if (e.type == "Point") os << ", \"pointAngle\": " << JsonNumber(e.point_angle);
        os << ", \"blockHeaderHandle\": \"" << std::hex
           << (IsInsertKind(e.type) ? e.block_handle
               : e.type == "Table" ? e.table_block_header_handle : 0)
           << std::dec << std::nouppercase
           << "\", \"name\": \"" << JsonEscape(e.name) << '"'
           << ", \"hasAttribs\": " << (e.has_attribs ? "true" : "false");
        if (IsInsertKind(e.type)) {
            os << ", \"isMInsert\": " << (e.is_minsert ? "true" : "false")
               << ", \"numCols\": " << e.minsert_cols << ", \"numRows\": " << e.minsert_rows
               << ", \"colSpacing\": " << JsonNumber(e.minsert_col_spacing)
               << ", \"rowSpacing\": " << JsonNumber(e.minsert_row_spacing);
        }
        os << ", \"solidFill\": " << (e.solid_fill ? "true" : "false");

        if (e.acis_data_len.has_value())
            os << ", \"acisDataLen\": " << *e.acis_data_len;
        if (!e.acis_vertices.empty()) {
            os << ", \"acisVertexCount\": " << e.acis_vertices.size() << ", \"acisVertices\": [";
            for (std::size_t v = 0; v < e.acis_vertices.size(); ++v) {
                os << "{\"x\": " << JsonNumber(e.acis_vertices[v].x)
                   << ", \"y\": " << JsonNumber(e.acis_vertices[v].y)
                   << ", \"z\": " << JsonNumber(e.acis_vertices[v].z) << '}'
                   << (v + 1 < e.acis_vertices.size() ? ", " : "");
            }
            os << ']';
        }
        if (e.acis_unknown_bit.has_value())
            os << ", \"acisUnknownBit\": " << (*e.acis_unknown_bit ? "true" : "false");
        os << ", \"closed\": " << ((e.type == "LwPolyline" || e.type == "Polyline2D")
                                       ? (e.closed ? "true" : "false")
                                       : "false")
           << ", \"plineGen\": " << (e.pline_gen ? "true" : "false");

        os << ", \"tag\": \"" << JsonEscape(e.attrib_tag) << '"'
           << ", \"prompt\": \"" << JsonEscape(e.attrib_prompt) << '"'
           << ", \"attFlags\": " << e.attrib_flags
           << ", \"attInvisible\": " << ((e.attrib_flags & 1) != 0 ? "true" : "false")
           << ", \"attConstant\": " << ((e.attrib_flags & 2) != 0 ? "true" : "false")
           << ", \"attVerifiable\": " << ((e.attrib_flags & 4) != 0 ? "true" : "false")
           << ", \"attPreset\": " << ((e.attrib_flags & 8) != 0 ? "true" : "false")
           << ", \"attFieldLength\": " << e.attrib_field_length;
        if (e.attrib_lock_position >= 0)
            os << ", \"attLockPositionFlag\": " << e.attrib_lock_position;
        os << ", \"textAttachment\": " << e.text_attachment
           << ", \"rectWidth\": " << JsonNumber(e.rect_width)
           << ", \"rectHeight\": " << JsonNumber(e.rect_height);
        if (e.type == "MText") os << ", \"definedHeight\": 0";
        os << ", \"lineSpacingStyle\": " << JsonNumber(e.line_spacing_style)
           << ", \"lineSpacingFactor\": " << JsonNumber(e.line_spacing_factor);
        if (e.type == "MText") {
            os << ", \"mtextLineSpacingUnknownBit\": false"
               << ", \"mtextFlowDir\": " << e.mtext_flow_dir << ", \"mtextXAxisDir\": ";
            NumArray3(os, e.mtext_x_axis_dir.x, e.mtext_x_axis_dir.y, e.mtext_x_axis_dir.z);
        }
        os << ", \"alignmentPoint\": ";
        NumArray2(os, e.alignment_point.x, e.alignment_point.y);
        os << ", \"obliqueAngle\": " << JsonNumber(e.oblique_angle)
           << ", \"textGenerationFlags\": " << e.text_generation_flags
           << ", \"textMirroredX\": " << ((e.text_generation_flags & 2) != 0 ? "true" : "false")
           << ", \"textMirroredY\": " << ((e.text_generation_flags & 4) != 0 ? "true" : "false");
        if (e.type == "Leader") {
            os << ", \"leaderAnnotType\": " << e.leader_annot_type
               << ", \"leaderPathType\": " << e.leader_path_type
               << ", \"leaderBoxHeight\": " << JsonNumber(e.leader_box_height)
               << ", \"leaderBoxWidth\": " << JsonNumber(e.leader_box_width)
               << ", \"leaderOrigin\": ";
            NumArray3(os, e.leader_origin.x, e.leader_origin.y, e.leader_origin.z);
            os << ", \"leaderExtrusion\": ";
            NumArray3(os, e.leader_extrusion.x, e.leader_extrusion.y, e.leader_extrusion.z);
            os << ", \"leaderXDirection\": ";
            NumArray3(os, e.leader_x_direction.x, e.leader_x_direction.y, e.leader_x_direction.z);
            os << ", \"leaderInsertionOffset\": ";
            NumArray3(os, e.leader_insertion_offset.x, e.leader_insertion_offset.y,
                      e.leader_insertion_offset.z);
            os << ", \"leaderEndPointProjection\": ";
            NumArray3(os, e.leader_end_point_projection.x, e.leader_end_point_projection.y,
                      e.leader_end_point_projection.z);
            os << ", \"leaderHooklineDir\": " << (e.leader_hookline_dir ? "true" : "false")
               << ", \"leaderArrowheadOn\": " << (e.leader_arrowhead_on ? "true" : "false")
               << ", \"leaderArrowheadType\": " << e.leader_arrowhead_type
               << ", \"leaderUnknownBit1\": " << (e.leader_unknown_bit1 ? "true" : "false")
               << ", \"leaderTailUnknownBit4\": " << (e.leader_tail_unknown_bit4 ? "true" : "false")
               << ", \"leaderTailUnknownBit5\": " << (e.leader_tail_unknown_bit5 ? "true" : "false");
        }
        if (e.type == "Dimension") WriteDimensionStyleKeys(os, e);
        if (e.type == "Polyline2D") {
            os << ", \"curveType\": " << e.curve_type
               << ", \"plineStartWidth\": " << JsonNumber(e.pline_start_width)
               << ", \"plineEndWidth\": " << JsonNumber(e.pline_end_width);
        }
        if (e.type == "3dFace") {
            os << ", \"faceInvisFlags\": " << e.face_invis_flags;
        }
        if (e.type == "Hatch") {
            os << ", \"hatchGradient\": " << (e.hatch_gradient ? "true" : "false")
               << ", \"hatchGradientAngle\": " << JsonNumber(e.hatch_gradient_angle)
               << ", \"hatchGradientShift\": " << JsonNumber(e.hatch_gradient_shift)
               << ", \"hatchGradientSingleColor\": "
               << (e.hatch_gradient_single_color ? "true" : "false")
               << ", \"hatchGradientTint\": " << JsonNumber(e.hatch_gradient_tint)
               << ", \"hatchGradientColorCount\": " << e.hatch_gradient_color_count
               << ", \"hatchAssociative\": " << (e.hatch_associative ? "true" : "false")
               << ", \"hatchPathFlags\": ";
            NumArray(os, std::vector<double>(e.hatch_path_flags.begin(),
                                             e.hatch_path_flags.end()));
            os << ", \"hatchArcCcw\": [], \"hatchEllipseCcw\": [], \"hatchSplines\": [";
            for (std::size_t s = 0; s < e.hatch_splines.size(); ++s) {
                os << "{\"degree\": " << e.hatch_splines[s].degree
                   << ", \"rational\": " << (e.hatch_splines[s].rational ? "true" : "false")
                   << ", \"periodic\": " << (e.hatch_splines[s].periodic ? "true" : "false")
                   << '}' << (s + 1 < e.hatch_splines.size() ? ", " : "");
            }
            os << "]"
               << ", \"hatchPatternName\": \"" << JsonEscape(e.text) << '"'
               << ", \"hatchStyle\": " << e.hatch_style
               << ", \"hatchPatternType\": " << e.hatch_pattern_type
               << ", \"hatchPathCount\": " << e.hatch_path_count;
            if (e.hatch_pattern_angle.has_value())
                os << ", \"hatchPatternAngle\": " << JsonNumber(*e.hatch_pattern_angle);
            if (e.hatch_pattern_scale.has_value())
                os << ", \"hatchPatternScale\": " << JsonNumber(*e.hatch_pattern_scale);
            if (e.hatch_pattern_double.has_value())
                os << ", \"hatchPatternDouble\": " << (*e.hatch_pattern_double ? "true" : "false");
            os << ", \"hatchPatternLineCount\": " << e.hatch_pattern_lines.size();
            if (!e.hatch_pattern_lines.empty()) {
                os << ", \"hatchPatternLines\": [";
                for (std::size_t l = 0; l < e.hatch_pattern_lines.size(); ++l) {
                    const auto& ln = e.hatch_pattern_lines[l];
                    os << "{\"angle\": " << JsonNumber(ln.angle) << ", \"base\": ";
                    NumArray2(os, ln.base_point.x, ln.base_point.y);
                    os << ", \"offset\": ";
                    NumArray2(os, ln.offset.x, ln.offset.y);
                    os << ", \"dashes\": ";
                    NumArray(os, ln.dashes);
                    os << '}' << (l + 1 < e.hatch_pattern_lines.size() ? ", " : "");
                }
                os << ']';
            }
            if (e.hatch_pixel_size.has_value())
                os << ", \"hatchPixelSize\": " << JsonNumber(*e.hatch_pixel_size);
            os << ", \"hatchSeedCount\": " << e.hatch_seed_points.size()
               << ", \"hatchSeedPoints\": [";
            for (std::size_t s = 0; s < e.hatch_seed_points.size(); ++s) {
                os << "{\"x\": " << JsonNumber(e.hatch_seed_points[s].x)
                   << ", \"y\": " << JsonNumber(e.hatch_seed_points[s].y) << '}'
                   << (s + 1 < e.hatch_seed_points.size() ? ", " : "");
            }
            os << ']';
        }
        if (e.type == "Viewport") {
            os << ", \"vportLensLength\": " << JsonNumber(e.vport_lens_length)
               << ", \"vportCircleZoom\": " << e.vport_circle_zoom;
            if (e.vport_grid_major >= 0)
                os << ", \"vportGridMajor\": " << e.vport_grid_major;
            os << ", \"vportSnapBase\": ";
            NumArray2(os, e.vport_snap_base.x, e.vport_snap_base.y);
            os << ", \"vportSnapUnit\": ";
            NumArray2(os, e.vport_snap_unit.x, e.vport_snap_unit.y);
            os << ", \"vportGridUnit\": ";
            NumArray2(os, e.vport_grid_unit.x, e.vport_grid_unit.y);
            os << ", \"vportNumFrozenLayers\": " << e.vport_num_frozen_layers
               << ", \"vportStatusFlag\": " << e.vport_status_flag
               << ", \"vportStyleSheet\": \"" << JsonEscape(e.vport_style_sheet) << '"'
               << ", \"vportRenderMode\": " << static_cast<int>(e.vport_render_mode)
               << ", \"vportUcsAtOrigin\": " << (e.vport_ucs_at_origin ? "true" : "false")
               << ", \"vportUcsVp\": " << (e.vport_ucs_vp ? "true" : "false")
               << ", \"vportUcsOrigin\": ";
            NumArray3(os, e.vport_ucs_origin.x, e.vport_ucs_origin.y, e.vport_ucs_origin.z);
            os << ", \"vportUcsXDir\": ";
            NumArray3(os, e.vport_ucs_x_dir.x, e.vport_ucs_x_dir.y, e.vport_ucs_x_dir.z);
            os << ", \"vportUcsYDir\": ";
            NumArray3(os, e.vport_ucs_y_dir.x, e.vport_ucs_y_dir.y, e.vport_ucs_y_dir.z);
            os << ", \"vportUcsElevation\": " << JsonNumber(e.vport_ucs_elevation)
               << ", \"vportUcsOrthoView\": " << e.vport_ucs_ortho_view;
            if (e.vport_shade_plot_mode >= 0)
                os << ", \"vportShadePlotMode\": " << e.vport_shade_plot_mode;
            os << ", \"vportHasLighting\": " << (e.vport_has_lighting ? "true" : "false");
            if (e.vport_has_lighting) {
                os << ", \"vportUseDefaultLights\": "
                   << (e.vport_use_default_lights ? "true" : "false")
                   << ", \"vportDefaultLightingType\": " << e.vport_default_lighting_type
                   << ", \"vportBrightness\": " << JsonNumber(e.vport_brightness)
                   << ", \"vportContrast\": " << JsonNumber(e.vport_contrast)
                   << ", \"vportAmbientColorIndex\": " << e.vport_ambient_color_index;
            }
        }
        if (e.type == "MText") {
            os << ", \"mtextBgFillScale\": " << JsonNumber(e.mtext_bg_fill_scale)
               << ", \"mtextBgFillTrans\": " << JsonNumber(e.mtext_bg_fill_trans);
        }
        os << ", \"horizMode\": " << e.horiz_mode
           << ", \"vertMode\": " << e.vert_mode
           << ", \"textStyleHandle\": \"" << std::hex << e.text_style_handle << std::dec
           << std::nouppercase << '"';
        if (!e.text_style_name.empty())
            os << ", \"textStyleName\": \"" << JsonEscape(e.text_style_name) << '"';
        os << ", \"vportWidth\": " << JsonNumber(e.type == "Viewport" ? e.width : 0.0)
           << ", \"vportViewCenter\": ";
        if (e.type == "Viewport") NumArray2(os, e.vport_view_center.x, e.vport_view_center.y);
        else os << "[0, 0]";
        os << ", \"vportViewSize\": " << JsonNumber(e.vport_view_size)
           << ", \"vportTwist\": " << JsonNumber(e.vport_twist)
           << ", \"vportSnapAngle\": " << JsonNumber(e.vport_snap_angle)
           << ", \"vportViewTarget\": ";
        NumArray2(os, e.vport_view_target.x, e.vport_view_target.y);
        os << ", \"vportViewDirection\": ";
        NumArray2(os, e.vport_view_direction.x, e.vport_view_direction.y);
        os << ", \"vportFrontClipZ\": " << JsonNumber(e.vport_front_clip_z)
           << ", \"vportBackClipZ\": " << JsonNumber(e.vport_back_clip_z)
           << ", \"tableColumns\": " << e.table_columns
           << ", \"tableRows\": " << e.table_rows;
        if (e.type == "Table") {

            os << ", \"tableFlag\": " << e.table_flag;
            if (e.table_style_handle != 0)
                os << ", \"tableStyleHandle\": \"" << std::hex << e.table_style_handle
                   << std::dec << std::nouppercase << '"';
            if (!e.table_style_name.empty())
                os << ", \"tableStyleName\": \"" << JsonEscape(e.table_style_name) << '"';
            os << ", \"tableHorizDirection\": ";
            NumArray2(os, e.table_horiz_direction.x, e.table_horiz_direction.y);
            os << ", \"tableColWidths\": ";
            NumArray(os, e.table_col_widths);
            os << ", \"tableRowHeights\": ";
            NumArray(os, e.table_row_heights);
            const bool any_col_style = !e.table_col_style_ids.empty() &&
                std::any_of(e.table_col_style_ids.begin(), e.table_col_style_ids.end(),
                            [](std::int32_t v) { return v != 0; });
            if (any_col_style) {
                os << ", \"tableColStyleIds\": ";
                NumArray(os, std::vector<double>(e.table_col_style_ids.begin(),
                                                 e.table_col_style_ids.end()));
            }
            const bool any_row_style = !e.table_row_style_ids.empty() &&
                std::any_of(e.table_row_style_ids.begin(), e.table_row_style_ids.end(),
                            [](std::int32_t v) { return v != 0; });
            if (any_row_style) {
                os << ", \"tableRowStyleIds\": ";
                NumArray(os, std::vector<double>(e.table_row_style_ids.begin(),
                                                 e.table_row_style_ids.end()));
            }
            if (e.table_tail_unknown_bs != 0)
                os << ", \"tableTailUnknownBs\": " << e.table_tail_unknown_bs;
            if (e.table_head_version_slot != 0)
                os << ", \"tableHeadVersionSlot\": " << e.table_head_version_slot;
            if (!e.table_break_rows.empty()) {
                os << ", \"tableBreakRows\": [";
                for (std::size_t b = 0; b < e.table_break_rows.size(); ++b) {
                    os << '[' << JsonNumber(e.table_break_rows[b].position.x) << ", "
                       << JsonNumber(e.table_break_rows[b].position.y) << ", "
                       << JsonNumber(e.table_break_rows[b].position.z) << ", "
                       << e.table_break_rows[b].start << ", "
                       << e.table_break_rows[b].end << ']'
                       << (b + 1 < e.table_break_rows.size() ? ", " : "");
                }
                os << ']';
            }
            if (!e.table_merged_cells.empty()) {
                os << ", \"tableMergedCells\": [";
                for (std::size_t m = 0; m < e.table_merged_cells.size(); ++m) {
                    os << '[' << e.table_merged_cells[m].top << ", "
                       << e.table_merged_cells[m].left << ", "
                       << e.table_merged_cells[m].bottom << ", "
                       << e.table_merged_cells[m].right << ']'
                       << (m + 1 < e.table_merged_cells.size() ? ", " : "");
                }
                os << ']';
            }
            os << ", \"tableCells\": [";
            for (std::size_t c = 0; c < e.table_cells.size(); ++c) {
                const auto& cell = e.table_cells[c];
                os << "{\"type\": " << cell.type;
                if (!cell.text.empty()) os << ", \"text\": \"" << JsonEscape(cell.text) << '"';
                if (!cell.formatted_value.empty() && cell.formatted_value != cell.text)
                    os << ", \"formattedValue\": \"" << JsonEscape(cell.formatted_value) << '"';
                if (!cell.tooltip.empty()) os << ", \"tooltip\": \"" << JsonEscape(cell.tooltip) << '"';
                if (cell.has_alignment) os << ", \"alignment\": " << cell.alignment;
                if (cell.has_text_height)
                    os << ", \"textHeight\": " << JsonNumber(cell.text_height);

                if (cell.text_style_handle != 0) {
                    os << ", \"textStyleHandle\": \"" << std::hex << cell.text_style_handle
                       << std::dec << std::nouppercase << '"';
                    if (!cell.text_style_name.empty())
                        os << ", \"textStyleName\": \"" << JsonEscape(cell.text_style_name) << '"';
                }
                if (!cell.custom_data.empty()) {
                    os << ", \"customData\": [";
                    for (std::size_t k = 0; k < cell.custom_data.size(); ++k) {
                        const auto& item = cell.custom_data[k];
                        os << '{';
                        if (!item.name.empty()) os << "\"name\": \"" << JsonEscape(item.name)
                                                   << "\", ";
                        os << "\"dataType\": " << item.data_type;
                        if (item.value_flags != 0) os << ", \"flags\": " << item.value_flags;
                        if (item.long_value != 0) os << ", \"long\": " << item.long_value;
                        if (item.double_value != 0.0)
                            os << ", \"double\": " << JsonNumber(item.double_value);
                        if (!item.text.empty()) os << ", \"text\": \"" << JsonEscape(item.text)
                                                   << '"';
                        os << '}' << (k + 1 < cell.custom_data.size() ? ", " : "");
                    }
                    os << ']';
                }
                if (cell.edge_flags != 0) os << ", \"edgeFlags\": " << cell.edge_flags;
                if (cell.cell_flag_override != 0)
                    os << ", \"cellFlagOverride\": " << cell.cell_flag_override;
                if (cell.virtual_edge_flag != 0)
                    os << ", \"virtualEdgeFlag\": " << cell.virtual_edge_flag;
                if (cell.value_data_type != 0) {
                    os << ", \"valueDataType\": " << cell.value_data_type
                       << ", \"valueFormatFlags\": " << cell.value_format_flags
                       << ", \"valueUnitType\": " << cell.value_unit_type;
                }
                if (cell.rotation != 0.0) os << ", \"rotation\": " << JsonNumber(cell.rotation);
                if (cell.is_merged_value || cell.merged_width != 1 || cell.merged_height != 1)
                    os << ", \"merged\": " << (cell.is_merged_value ? "true" : "false")
                       << ", \"mergedWidth\": " << cell.merged_width
                       << ", \"mergedHeight\": " << cell.merged_height;
                if (cell.type == 2) os << ", \"blockScale\": " << JsonNumber(cell.block_scale);
                static const char* kEdgeKeys[8] = {"topLineWeight", "rightLineWeight",
                                                   "bottomLineWeight", "leftLineWeight",
                                                   "topVisibility", "rightVisibility",
                                                   "bottomVisibility", "leftVisibility"};
                for (int ei = 0; ei < 8; ++ei)
                    if (cell.edge_slots[ei].present)
                        os << ", \"" << kEdgeKeys[ei] << "\": " << cell.edge_slots[ei].value;
                if (cell.is_auto_fit) os << ", \"isAutoFit\": true";
                if (cell.has_override) os << ", \"hasOverride\": true";
                if (cell.has_bg_fill_none)
                    os << ", \"bgFillNone\": " << (cell.bg_fill_none ? "true" : "false");
                os << '}' << (c + 1 < e.table_cells.size() ? ", " : "");
            }
            os << ']';
            if (e.table_style_override.has_value()) {

                const auto& so = *e.table_style_override;
                os << ", \"tableStyleOverride\": {\"flag\": " << so.flag;
                if (so.has_title_suppressed)
                    os << ", \"titleSuppressed\": " << (so.title_suppressed ? "true" : "false");
                if (so.has_flow_direction) os << ", \"flowDirection\": " << so.flow_direction;
                if (so.has_horz_cell_margin)
                    os << ", \"horzCellMargin\": " << JsonNumber(so.horz_cell_margin);
                if (so.has_vert_cell_margin)
                    os << ", \"vertCellMargin\": " << JsonNumber(so.vert_cell_margin);
                if (so.has_data_row_height)
                    os << ", \"dataRowHeight\": " << JsonNumber(so.data_row_height);
                if (so.has_title_row_alignment)
                    os << ", \"titleRowAlignment\": " << so.title_row_alignment;
                if (so.has_header_row_alignment)
                    os << ", \"headerRowAlignment\": " << so.header_row_alignment;
                if (so.has_data_row_alignment)
                    os << ", \"dataRowAlignment\": " << so.data_row_alignment;
                if (so.has_title_row_height)
                    os << ", \"titleRowHeight\": " << JsonNumber(so.title_row_height);
                if (so.has_header_row_height)
                    os << ", \"headerRowHeight\": " << JsonNumber(so.header_row_height);
                if (so.has_title_fill_none)
                    os << ", \"titleFillNone\": " << (so.title_fill_none ? "true" : "false");
                if (so.has_header_fill_none)
                    os << ", \"headerFillNone\": " << (so.header_fill_none ? "true" : "false");
                if (so.has_data_fill_none)
                    os << ", \"dataFillNone\": " << (so.data_fill_none ? "true" : "false");
                static const char* kCmcKeys[6] = {"titleRowColor", "headerRowColor", "dataRowColor",
                                                  "titleFillColor", "headerFillColor", "dataFillColor"};
                const dwg::api::EntityInfo::TableCmcColorInfo* cmcs[6] = {
                    &so.title_row_color, &so.header_row_color, &so.data_row_color,
                    &so.title_fill_color, &so.header_fill_color, &so.data_fill_color};
                for (int ci = 0; ci < 6; ++ci) {
                    if (!cmcs[ci]->present) continue;
                    os << ", \"" << kCmcKeys[ci] << "\": {\"index\": " << cmcs[ci]->index
                       << ", \"rgb\": " << (cmcs[ci]->rgb & 0xFFFFFFu);
                    if (!cmcs[ci]->name.empty()) os << ", \"name\": \"" << JsonEscape(cmcs[ci]->name) << '"';
                    if (!cmcs[ci]->book_name.empty())
                        os << ", \"book\": \"" << JsonEscape(cmcs[ci]->book_name) << '"';
                    os << '}';
                }
                os << '}';
            }
            if (e.table_base_cell_style.has_value()) {
                const auto& bcs = *e.table_base_cell_style;
                os << ", \"baseCellStyle\": {\"marginOverrideFlags\": "
                   << bcs.margin_override_flags << ", \"margins\": ";
                NumArray(os, bcs.margins);
                if (bcs.has_content_format) {
                    os << ", \"cellAlignment\": " << bcs.cell_alignment
                       << ", \"textHeight\": " << JsonNumber(bcs.text_height);
                }
                os << '}';
            }
        }
        if (e.type == "Mline") {

            os << ", \"mlineScale\": " << JsonNumber(e.mline_scale)
               << ", \"mlineJustification\": " << e.mline_justification
               << ", \"mlineFlags\": " << e.mline_flags
               << ", \"mlineLineCount\": " << e.mline_line_count
               << ", \"mlineVertexCount\": " << e.mline_vertex_dirs.size()
               << ", \"mlineStyleHandle\": \"" << std::hex << e.mline_style_handle
               << std::dec << std::nouppercase << '"';
            if (!e.mline_style_name.empty())
                os << ", \"mlineStyleName\": \"" << JsonEscape(e.mline_style_name) << '"';
            auto WritePoints3 = [&os](const char* key, const std::vector<dwg::api::Point>& ps) {
                os << ", \"" << key << "\": [";
                for (std::size_t v = 0; v < ps.size(); ++v) {
                    NumArray3(os, ps[v].x, ps[v].y, ps[v].z);
                    if (v + 1 < ps.size()) os << ", ";
                }
                os << ']';
            };
            WritePoints3("mlineVertexDirs", e.mline_vertex_dirs);
            WritePoints3("mlineVertexMiters", e.mline_vertex_miters);
            auto WriteNested = [&os](const char* key,
                                     const std::vector<std::vector<std::vector<double>>>& vs) {
                os << ", \"" << key << "\": [";
                for (std::size_t v = 0; v < vs.size(); ++v) {
                    os << '[';
                    for (std::size_t l = 0; l < vs[v].size(); ++l) {
                        os << '[';
                        for (std::size_t k = 0; k < vs[v][l].size(); ++k)
                            os << JsonNumber(vs[v][l][k]) << (k + 1 < vs[v][l].size() ? ", " : "");
                        os << ']' << (l + 1 < vs[v].size() ? ", " : "");
                    }
                    os << ']' << (v + 1 < vs.size() ? ", " : "");
                }
                os << ']';
            };
            WriteNested("mlineLineSegParams", e.mline_line_seg_params);
            WriteNested("mlineLineAreaParams", e.mline_line_area_params);
        }
        if (e.type == "Tolerance") {
            os << ", \"tolDirX\": " << JsonNumber(e.tol_dir_x)
               << ", \"tolDirY\": " << JsonNumber(e.tol_dir_y)
               << ", \"tolDirZ\": " << JsonNumber(e.tol_dir_z);
        }
        os << ", \"measurement\": " << JsonNumber(e.measurement)
           << ", \"dimTextMid\": ";
        NumArray2(os, e.dim_text_mid.x, e.dim_text_mid.y);
        os << ", \"dimXLine1\": ";
        NumArray2(os, e.dim_xline1.x, e.dim_xline1.y);
        os << ", \"dimXLine2\": ";
        NumArray2(os, e.dim_xline2.x, e.dim_xline2.y);
        os << ", \"dimDefPoint\": ";
        NumArray2(os, e.dim_def_point.x, e.dim_def_point.y);
        os << ", \"dimDefPoint2\": ";
        NumArray2(os, e.dim_def_point2.x, e.dim_def_point2.y);
        os << ", \"dimLinePoint\": ";
        NumArray2(os, e.dim_line_point.x, e.dim_line_point.y);
        os << ", \"dimCenter\": ";
        NumArray2(os, e.dim_center.x, e.dim_center.y);
        os << ", \"dimBlockHandle\": \"" << std::hex << e.dim_block_handle << std::dec
           << std::nouppercase << '"';

        if (e.dim_style_handle != 0)
            os << ", \"dimStyleHandle\": \"" << std::hex << e.dim_style_handle << std::dec
               << std::nouppercase << '"';
        if (!e.dim_style_name.empty())
            os << ", \"dimStyleName\": \"" << JsonEscape(e.dim_style_name) << '"';

        if (e.dim_text_style_handle != 0)
            os << ", \"dimTextStyleHandle\": \"" << std::hex << e.dim_text_style_handle
               << std::dec << std::nouppercase << '"';
        if (!e.dim_text_style_name.empty())
            os << ", \"dimTextStyleName\": \"" << JsonEscape(e.dim_text_style_name) << '"';
        os << ", \"dimSubtype\": \"" << JsonEscape(e.dim_subtype_name)
           << "\", \"ltype\": \"" << JsonEscape(e.linetype_name) << '"';
        if (e.linetype_handle != 0)
            os << ", \"linetypeHandle\": \"" << std::hex << e.linetype_handle << std::dec
               << std::nouppercase << '"';
        os << ", \"vertexStartWidths\": ";

        if (e.type == "Vertex2D") os << "[]";
        else NumArray(os, e.vertex_start_widths);
        os << ", \"vertexEndWidths\": ";
        if (e.type == "Vertex2D") os << "[]";
        else NumArray(os, e.vertex_end_widths);

        const bool points_from_vertices = e.type == "LwPolyline" || e.type == "Leader" ||
                                          e.type == "Mline" || e.type == "Hatch" ||
                                          e.type == "MLeader" || e.type == "Spline";
        os << ", \"points\": ";
        if (e.type == "Dimension") WriteDimensionPointsArray(os, e);
        else if (points_from_vertices) {
            std::vector<dwg::api::Point> xy;
            xy.reserve(e.vertices.size());
            for (const auto& p : e.vertices) xy.push_back(dwg::api::Point{p.x, p.y, 0.0});
            PointArray2(os, xy);
        } else os << "[]";
        if (e.type == "MLeader") {

            os << ", \"mleaderScale\": " << JsonNumber(e.mleader_scale)
               << ", \"mleaderTextHeight\": " << JsonNumber(e.mleader_text_height)
               << ", \"mleaderArrowSize\": " << JsonNumber(e.mleader_arrow_size)
               << ", \"mleaderLandingGap\": " << JsonNumber(e.mleader_landing_gap)
               << ", \"mleaderDoglegLength\": " << JsonNumber(e.mleader_dogleg_length)
               << ", \"mleaderHasLanding\": " << (e.mleader_has_landing ? "true" : "false")
               << ", \"mleaderHasDogleg\": " << (e.mleader_has_dogleg ? "true" : "false")
               << ", \"mleaderHasContent\": " << (e.mleader_has_content ? "true" : "false")
               << ", \"mleaderContentType\": \"" << JsonEscape(e.mleader_content_type) << '"'
               << ", \"mleaderContentText\": \"" << JsonEscape(e.text) << '"'
               << ", \"mleaderLeaderCount\": " << e.mleader_leader_count
               << ", \"mleaderVertexCount\": " << e.mleader_vertex_count
               << ", \"mleaderClassVersion\": " << e.mleader_class_version
               << ", \"mleaderScaleFactor\": " << JsonNumber(e.mleader_scale_factor)
               << ", \"mleaderCaptured\": " << (e.mleader_captured ? "true" : "false")
               << ", \"mleaderStyleHandle\": \"" << std::hex << e.mleader_style_handle
               << std::dec << std::nouppercase << '"';
            if (!e.mleader_style_name.empty())
                os << ", \"mleaderStyleName\": \"" << JsonEscape(e.mleader_style_name) << '"';

            if (e.mleader_line_type_handle != 0)
                os << ", \"mleaderLineTypeHandle\": \"" << std::hex
                   << e.mleader_line_type_handle << std::dec << std::nouppercase << '"';
            if (!e.mleader_line_type_name.empty())
                os << ", \"mleaderLineTypeName\": \""
                   << JsonEscape(e.mleader_line_type_name) << '"';
            os <<

               ", \"mleaderTopLineWeight\": " << e.mleader_top_line_weight
               << ", \"mleaderNormalReversed\": " << (e.mleader_normal_reversed ? "true" : "false")
               << ", \"mleaderNegTextDir\": " << (e.mleader_neg_text_dir ? "true" : "false")
               << ", \"mleaderLineSpacingFactor\": " << JsonNumber(e.mleader_mtext_line_spacing_factor)
               << ", \"mleaderLineSpacingStyle\": " << e.mleader_mtext_line_spacing_style
               << ", \"mleaderTextAlignment\": " << e.mleader_mtext_alignment
               << ", \"mleaderTextFlow\": " << e.mleader_mtext_flow
               << ", \"mleaderBgScale\": " << JsonNumber(e.mleader_bg_scale)
               << ", \"mleaderBgTransparency\": " << e.mleader_bg_transparency
               << ", \"mleaderIsBgFill\": " << (e.mleader_is_bg_fill ? "true" : "false")
               << ", \"mleaderIsBgMaskFill\": " << (e.mleader_is_bg_mask_fill ? "true" : "false")
               << ", \"mleaderColType\": " << e.mleader_col_type
               << ", \"mleaderHeightAuto\": " << (e.mleader_height_auto ? "true" : "false")
               << ", \"mleaderColWidth\": " << JsonNumber(e.mleader_col_width)
               << ", \"mleaderColGutter\": " << JsonNumber(e.mleader_col_gutter)
               << ", \"mleaderColFlowReversed\": " << (e.mleader_col_flow_reversed ? "true" : "false")
               << ", \"mleaderWordBreak\": " << (e.mleader_word_break ? "true" : "false")
               << ", \"mleaderMTextUnknownTailBit\": "
               << (e.mleader_mtext_unknown_tail_bit ? "true" : "false")
               << ", \"mleaderBlockRotation\": " << JsonNumber(e.mleader_block_rotation);
            Point3Key(os, "mleaderContentNormal", e.mleader_content_normal);
            Point3Key(os, "mleaderCtxBlockNormal", e.mleader_ctx_block_normal);
            Point3Key(os, "mleaderCtxBlockLocation", e.mleader_ctx_block_location);
            if (!e.mleader_ctx_block_transform.empty()) {
                os << ", \"mleaderCtxBlockTransform\": ";
                NumArray(os, e.mleader_ctx_block_transform);
            }
            Point3Key(os, "mleaderBasePoint", e.mleader_base_point);
            Point3Key(os, "mleaderBaseDir", e.mleader_base_dir);
            Point3Key(os, "mleaderBaseVert", e.mleader_base_vert);
            Point3Key(os, "mleaderContentBase", e.mleader_content_base);
            Point3Key(os, "mleaderContentLocation", e.mleader_content_location);
            Point3Key(os, "mleaderContentDirection", e.mleader_content_direction);
            os << ", \"mleaderContentRotation\": " << JsonNumber(e.mleader_content_rotation)
               << ", \"mleaderContentWidth\": " << JsonNumber(e.mleader_content_width)
               << ", \"mleaderContentHeight\": " << JsonNumber(e.mleader_content_height);
            Point3Key(os, "mleaderBlockScale", e.mleader_block_scale);
            Point3Key(os, "mleaderCtxBlockScale", e.mleader_ctx_block_scale);
            os << ", \"mleaderOverrideFlags\": " << e.mleader_override_flags
               << ", \"mleaderTypeBs\": " << e.mleader_type_bs
               << ", \"mleaderStyleAttachment\": " << e.mleader_style_attachment
               << ", \"mleaderIsAnnotative\": " << (e.mleader_is_annotative ? "true" : "false")
               << ", \"mleaderHasTextFrame\": " << (e.mleader_has_text_frame ? "true" : "false")
               << ", \"mleaderIpeAlignment\": " << e.mleader_ipe_alignment
               << ", \"mleaderJustification\": " << e.mleader_justification
               << ", \"mleaderAttachTop\": " << e.mleader_attach_top
               << ", \"mleaderAttachBottom\": " << e.mleader_attach_bottom
               << ", \"mleaderIsTextExtended\": " << (e.mleader_is_text_extended ? "true" : "false")
               << ", \"mleaderContentStyleHandle\": \"" << std::hex
               << e.mleader_content_style_handle_json << std::dec << std::nouppercase << '"';
            if (!e.mleader_content_style_name.empty())
                os << ", \"mleaderContentStyleName\": \""
                   << JsonEscape(e.mleader_content_style_name) << '"';
            os << ", \"mleaderCtxTextLeft\": " << e.mleader_ctx_text_left
               << ", \"mleaderCtxTextRight\": " << e.mleader_ctx_text_right
               << ", \"mleaderCtxTextAngleType\": " << e.mleader_ctx_text_angle_type
               << ", \"mleaderCtxTextTop\": " << e.mleader_ctx_text_top
               << ", \"mleaderCtxTextBottom\": " << e.mleader_ctx_text_bottom
               << ", \"mleaderCtxTextAlignment\": " << e.mleader_ctx_text_alignment
               << ", \"mleaderTextLeft\": " << e.mleader_text_left
               << ", \"mleaderTextRight\": " << e.mleader_text_right
               << ", \"mleaderTextAngleType\": " << e.mleader_text_angle_type;
            MLeaderColorSlot(os, "mleaderTopLineColor", e.mleader_top_line_color);
            MLeaderColorSlot(os, "mleaderTopTextColor", e.mleader_top_text_color);
            MLeaderColorSlot(os, "mleaderTopBlockColor", e.mleader_top_block_color);
            MLeaderColorSlot(os, "mleaderContextTextColor", e.mleader_context_text_color);
            MLeaderColorSlot(os, "mleaderContextBackgroundColor",
                             e.mleader_context_background_color);
            MLeaderColorSlot(os, "mleaderContextBlockColor", e.mleader_context_block_color);
        }
        if (e.type == "Spline") {
            os << ", \"splineScenario\": " << e.spline_scenario
               << ", \"splineDegree\": " << e.spline_degree
               << ", \"splineNurbs\": " << (e.spline_nurbs ? "true" : "false")
               << ", \"splineKnotCount\": " << e.spline_knots.size()
               << ", \"splineCtrlCount\": " << e.spline_ctrl_x.size()
               << ", \"splineFitCount\": " << e.spline_fit_points.size()
               << ", \"splineRational\": " << (e.spline_rational ? "true" : "false")
               << ", \"splineClosed\": " << (e.spline_closed ? "true" : "false")
               << ", \"splinePeriodic\": " << (e.spline_periodic ? "true" : "false")
               << ", \"splineKnotParam\": " << e.spline_knot_param;
            if (e.spline_nurbs) {
                os << ", \"splineKnots\": ";
                NumArray(os, e.spline_knots);
                os << ", \"splineCtrlX\": ";
                NumArray(os, e.spline_ctrl_x);
                os << ", \"splineCtrlY\": ";
                NumArray(os, e.spline_ctrl_y);
                if (!e.spline_weights.empty()) {
                    os << ", \"splineWeights\": ";
                    NumArray(os, e.spline_weights);
                }
                os << ", \"splineKnotTol\": " << JsonNumber(e.spline_knot_tol)
                   << ", \"splineCtrlTol\": " << JsonNumber(e.spline_ctrl_tol);
            } else {
                if (!e.spline_fit_points.empty()) {
                    os << ", \"splineFitPoints\": [";
                    for (std::size_t f = 0; f < e.spline_fit_points.size(); ++f) {
                        NumArray3(os, e.spline_fit_points[f].x, e.spline_fit_points[f].y,
                                  e.spline_fit_points[f].z);
                        if (f + 1 < e.spline_fit_points.size()) os << ", ";
                    }
                    os << ']';
                }
                os << ", \"splineBeginTangent\": ";
                NumArray3(os, e.spline_begin_tangent.x, e.spline_begin_tangent.y,
                          e.spline_begin_tangent.z);
                os << ", \"splineEndTangent\": ";
                NumArray3(os, e.spline_end_tangent.x, e.spline_end_tangent.y,
                          e.spline_end_tangent.z);
                os << ", \"splineFitTol\": " << JsonNumber(e.spline_fit_tol);
            }
        }
        os << ", \"bulges\": ";

        if (e.type == "Vertex2D" || e.type == "Polyline2D") os << "[]";
        else NumArray(os, e.bulges);
        os << ", \"corners\": ";
        PointArray2(os, e.corners);
        if (e.type == "3dFace") {
            os << ", \"cornerZs\": ";
            NumArray(os, e.corner_zs);
            os << ", \"cornerZIsZero\": " << (e.corner_z_is_zero ? "true" : "false");
        }

        if (e.type == "Wipeout") {
            os << ", \"wipeoutWidth\": " << JsonNumber(e.width)
               << ", \"wipeoutHeight\": " << JsonNumber(e.height)
               << ", \"wipeoutDisplayProps\": " << e.wipeout_display_props
               << ", \"wipeoutClipBoundaryType\": " << e.wipeout_clip_boundary_type
               << ", \"wipeoutClipping\": " << (e.wipeout_clipping ? "true" : "false")
               << ", \"wipeoutBrightness\": " << static_cast<int>(e.wipeout_brightness)
               << ", \"wipeoutContrast\": " << static_cast<int>(e.wipeout_contrast)
               << ", \"wipeoutFade\": " << static_cast<int>(e.wipeout_fade)
               << ", \"wipeoutHasInlineHandles\": "
               << (e.wipeout_has_inline_handles ? "true" : "false")
               << ", \"wipeoutDegenerate\": " << (e.wipeout_degenerate ? "true" : "false");
        }

        if (!e.hyperlinks.empty()) {
            os << ", \"hyperlinks\": [";
            for (std::size_t i = 0; i < e.hyperlinks.size(); ++i) {
                const dwg::api::EntityHyperlink& link = e.hyperlinks[i];
                os << (i == 0 ? "" : ", ") << "{\"url\": \"" << JsonEscape(link.url)
                   << "\", \"description\": \"" << JsonEscape(link.description) << "\"}";
            }
            os << ']';
        }
        os << '}';
}

void WriteEntitiesJson(std::ostringstream& os, const std::vector<dwg::api::EntityInfo>& entities) {
    for (std::size_t i = 0; i < entities.size(); ++i) {
        WriteEntityJson(os, entities[i]);
        os << (i + 1 < entities.size() ? "," : "") << '\n';
    }
}

void WriteArcAlignedEntitiesJson(
    std::ostringstream& os,
    const std::vector<dwg::api::Database::ArcAlignedTextInfo>& captures,
    bool has_preceding) {
    for (std::size_t i = 0; i < captures.size(); ++i) {
        const auto& c = captures[i];

        os << "    " << (i == 0 && has_preceding ? "," : "")
           << "{\"kind\": \"arc_aligned_text\""
           << ", \"handle\": \"" << std::hex << c.handle << std::dec << std::nouppercase
           << '"'
           << ", \"text\": \"" << JsonEscape(c.text) << '"'
           << ", \"center_x\": " << JsonNumber(c.center_x)
           << ", \"center_y\": " << JsonNumber(c.center_y)
           << ", \"radius\": " << JsonNumber(c.radius)
           << ", \"height\": " << JsonNumber(c.height)
           << ", \"start_angle\": " << JsonNumber(c.start_angle)
           << ", \"font_name\": \"" << JsonEscape(c.font_name) << '"'
           << ", \"captured\": " << (c.captured ? "true" : "false")
           << '}' << (i + 1 < captures.size() ? "," : "") << '\n';
    }
}

}
