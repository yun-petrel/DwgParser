#include "dwg/api/write_export.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <iostream>
#include <optional>
#include <set>
#include <string_view>
#include <vector>

#include "dwg/core/compat/utf8.hpp"
#include "dwg/core/diagnostics.hpp"
#include "dwg/core/format/class_table.hpp"
#include "dwg/core/format/container_r2000.hpp"
#include "dwg/core/format/container_r2004.hpp"
#include "dwg/core/format/container_r2007.hpp"
#include "dwg/core/format/r2000_stream_rebuild.hpp"
#include "dwg/core/format/r2000_writer.hpp"
#include "dwg/core/format/r2004_writer.hpp"
#include "dwg/core/format/r2007_writer.hpp"
#include "dwg/core/format/section_transform.hpp"
#include "dwg/core/objects/polyline2d_frame_ops.hpp"
#include "dwg/core/objects/circle_geometry_codec.hpp"
#include "dwg/core/objects/dimension_geometry_codec.hpp"
#include "dwg/core/objects/ellipse_geometry_codec.hpp"
#include "dwg/core/objects/insert_geometry_codec.hpp"
#include "dwg/core/objects/line_geometry_codec.hpp"
#include "dwg/core/objects/lw_polyline_geometry_codec.hpp"
#include "dwg/core/objects/mleader_geometry_codec.hpp"
#include "dwg/core/objects/mtext_geometry_codec.hpp"
#include "dwg/core/objects/object_stream_edit.hpp"
#include "dwg/core/objects/point_geometry_codec.hpp"
#include "dwg/core/objects/polyline2d_geometry_codec.hpp"
#include "dwg/core/objects/solid_geometry_codec.hpp"
#include "dwg/core/objects/table_geometry_codec.hpp"
#include "dwg/core/objects/text_geometry_codec.hpp"
#include "dwg/core/objects/viewport_geometry_codec.hpp"
#include "dwg/core/objects/wipeout_geometry_codec.hpp"
#include "dwg/core/version.hpp"
#include "write_export_internal.hpp"

namespace dwg::api {

std::uint8_t ClampByte(double v) {
    if (v <= 0.0) return 0;
    if (v >= 255.0) return 255;
    return static_cast<std::uint8_t>(v + 0.5);
}

std::int16_t ClampI16(double v) {
    if (v <= -32768.0) return -32768;
    if (v >= 32767.0) return 32767;
    return static_cast<std::int16_t>(v + (v >= 0.0 ? 0.5 : -0.5));
}

constexpr std::int16_t kTypeAttDefFrameCode = 0x03;

bool ApplyThinTableScalar(const dwg::core::objects::TableGeometryValue& t,
                          std::uint32_t bit, double* slot, double v) {
    if (t.thick_form) return false;
    if (!t.thin.has_override || (t.thin.override_flags & bit) == 0u) return false;
    *slot = v;
    return true;
}

bool ApplyScalar(const dwg::core::objects::GeometryEditView& view, EditField f, double v,
                 bool allow_resize, int index, std::int16_t type_code,
                 dwg::core::DwgVersion version) {
    switch (f) {
        case EditField::kStartX: if (view.line == nullptr) return false; view.line->start.x = v; return true;
        case EditField::kStartY: if (view.line == nullptr) return false; view.line->start.y = v; return true;
        case EditField::kStartZ: if (view.line == nullptr) return false; view.line->start.z = v; return true;
        case EditField::kEndX: if (view.line == nullptr) return false; view.line->end.x = v; return true;
        case EditField::kEndY: if (view.line == nullptr) return false; view.line->end.y = v; return true;
        case EditField::kEndZ: if (view.line == nullptr) return false; view.line->end.z = v; return true;
        case EditField::kCenterX: if (view.circle) { view.circle->center.x = v; return true; }
                                  if (view.arc) { view.arc->center.x = v; return true; }
                                  if (view.ellipse) { view.ellipse->center.x = v; return true; }
                                  return false;
        case EditField::kCenterY: if (view.circle) { view.circle->center.y = v; return true; }
                                  if (view.arc) { view.arc->center.y = v; return true; }
                                  if (view.ellipse) { view.ellipse->center.y = v; return true; }
                                  return false;
        case EditField::kCenterZ: if (view.circle) { view.circle->center.z = v; return true; }
                                  if (view.arc) { view.arc->center.z = v; return true; }
                                  if (view.ellipse) { view.ellipse->center.z = v; return true; }
                                  return false;
        case EditField::kRadius: if (view.circle) { view.circle->radius = v; return true; }
                                 if (view.arc) { view.arc->radius = v; return true; }
                                 return false;
        case EditField::kClosed:

            if (view.lw_polyline == nullptr) return false;
            if (v != 0.0) {
                view.lw_polyline->flag =
                    static_cast<std::int16_t>(view.lw_polyline->flag | 512);
            } else {
                view.lw_polyline->flag =
                    static_cast<std::int16_t>(view.lw_polyline->flag & ~512);
            }
            return true;
        case EditField::kElevation:

            if (view.lw_polyline == nullptr) return false;
            view.lw_polyline->elevation = v;
            if (v != 0.0) {
                view.lw_polyline->flag =
                    static_cast<std::int16_t>(view.lw_polyline->flag | 8);
            } else {
                view.lw_polyline->flag =
                    static_cast<std::int16_t>(view.lw_polyline->flag & ~8);
            }
            return true;
        case EditField::kConstantWidth:

            if (view.lw_polyline == nullptr || v < 0.0) return false;
            view.lw_polyline->constant_width = v;
            if (v != 0.0) {
                view.lw_polyline->flag =
                    static_cast<std::int16_t>(view.lw_polyline->flag | 4);
            } else {
                view.lw_polyline->flag =
                    static_cast<std::int16_t>(view.lw_polyline->flag & ~4);
            }
            return true;
        case EditField::kThickness:

            if (view.lw_polyline != nullptr) {
                view.lw_polyline->thickness = v;
                if (v != 0.0) {
                    view.lw_polyline->flag =
                        static_cast<std::int16_t>(view.lw_polyline->flag | 2);
                } else {
                    view.lw_polyline->flag =
                        static_cast<std::int16_t>(view.lw_polyline->flag & ~2);
                }
                return true;
            }

            if (view.line) { view.line->thickness = v; return true; }
            if (view.circle) { view.circle->thickness = v; return true; }
            if (view.arc) { view.arc->thickness = v; return true; }
            if (view.point) { view.point->thickness = v; return true; }
            if (view.text) { view.text->thickness = v; return true; }
            if (view.polyline2d) { view.polyline2d->thickness = v; return true; }
            return false;
        case EditField::kStartAngle: if (view.arc) { view.arc->start_angle = v; return true; }
                                     if (view.ellipse) { view.ellipse->start_angle = v; return true; }
                                     return false;
        case EditField::kEndAngle: if (view.arc) { view.arc->end_angle = v; return true; }
                                   if (view.ellipse) { view.ellipse->end_angle = v; return true; }
                                   return false;
        case EditField::kMajorX: if (view.ellipse) { view.ellipse->major_axis.x = v; return true; } return false;
        case EditField::kMajorY: if (view.ellipse) { view.ellipse->major_axis.y = v; return true; } return false;
        case EditField::kMajorZ: if (view.ellipse) { view.ellipse->major_axis.z = v; return true; } return false;
        case EditField::kAxisRatio: if (view.ellipse) { view.ellipse->axis_ratio = v; return true; } return false;
        case EditField::kPositionX:
            if (view.point) { view.point->position.x = v; return true; }
            if (view.text) {

                view.text->insertion_x = v;
                return true;
            }
            if (view.mtext) { view.mtext->insertion.x = v; return true; }
            if (view.insert) { view.insert->position.x = v; return true; }
            if (view.wipeout) { view.wipeout->insert_point.x = v; return true; }
            if (view.table) { view.table->ins_x = v; return true; }
            return false;
        case EditField::kPositionY:
            if (view.point) { view.point->position.y = v; return true; }
            if (view.text) {
                view.text->insertion_y = v;
                return true;
            }
            if (view.mtext) { view.mtext->insertion.y = v; return true; }
            if (view.insert) { view.insert->position.y = v; return true; }
            if (view.wipeout) { view.wipeout->insert_point.y = v; return true; }
            if (view.table) { view.table->ins_y = v; return true; }
            return false;
        case EditField::kPositionZ:
            if (view.point) { view.point->position.z = v; return true; }
            if (view.text) {

                if ((view.text->data_flags & 1u) != 0u && !allow_resize) return false;
                view.text->elevation = v;
                if (allow_resize) view.text->data_flags =
                    static_cast<std::uint8_t>(view.text->data_flags & ~1u);
                return true;
            }
            if (view.mtext) { view.mtext->insertion.z = v; return true; }
            if (view.insert) { view.insert->position.z = v; return true; }
            if (view.wipeout) { view.wipeout->insert_point.z = v; return true; }
            if (view.table) { view.table->ins_z = v; return true; }
            return false;
        case EditField::kHeight:
            if (view.text) { view.text->height = v; return true; }
            if (view.mtext) { view.mtext->text_height = v; return true; }
            return false;
        case EditField::kRotation:
            if (view.mtext) {

                if (!std::isfinite(v)) return false;
                view.mtext->x_axis_dir.x = std::cos(v);
                view.mtext->x_axis_dir.y = std::sin(v);
                return true;
            }
            if (view.insert) { view.insert->rotation = v; return true; }
            if (view.text) {

                if ((view.text->data_flags & 8u) != 0u && !allow_resize) return false;
                view.text->rotation = v;
                if (allow_resize) view.text->data_flags =
                    static_cast<std::uint8_t>(view.text->data_flags & ~8u);
                return true;
            }
            if (view.table) {

                if (!view.table->thick_form && view.table->rotation_is_zero) return false;
                view.table->rotation = v;
                return true;
            }
            return false;
        case EditField::kWidthFactor:
            if (view.text) {
                if ((view.text->data_flags & 16u) != 0u && !allow_resize) return false;
                view.text->width_factor = v;
                if (allow_resize) view.text->data_flags =
                    static_cast<std::uint8_t>(view.text->data_flags & ~16u);
                return true;
            }
            return false;
        case EditField::kRectWidth:
            if (view.mtext) { view.mtext->rect_width = v; return true; }
            return false;
        case EditField::kAlignmentX:
            if (view.text) {

                view.text->data_flags = static_cast<std::uint8_t>(view.text->data_flags & ~0x02u);
                view.text->alignment_x = v;
                return true;
            }
            return false;
        case EditField::kAlignmentY:
            if (view.text) {
                view.text->data_flags = static_cast<std::uint8_t>(view.text->data_flags & ~0x02u);
                view.text->alignment_y = v;
                return true;
            }
            return false;
        case EditField::kJustify:
            if (view.text) {

                if (!std::isfinite(v) || v != std::floor(v) || v < 0.0 || v > 23.0)
                    return false;
                const int code = static_cast<int>(v);
                const int vert = code / 6;
                const int horiz = code % 6;
                if (vert > 3 || (vert > 0 && horiz > 2)) return false;
                view.text->halign = static_cast<std::int16_t>(horiz);
                view.text->valign = static_cast<std::int16_t>(vert);

                view.text->data_flags =
                    static_cast<std::uint8_t>(view.text->data_flags & ~(0x40u | 0x80u));
                if (horiz != 0 || vert != 0) {

                    view.text->data_flags =
                        static_cast<std::uint8_t>(view.text->data_flags & ~0x02u);
                }
                return true;
            }
            return false;
        case EditField::kAttachment:
            if (view.mtext) {

                if (!std::isfinite(v) || v != std::floor(v) || v < 1.0 || v > 9.0)
                    return false;
                view.mtext->attachment = static_cast<std::int16_t>(v);
                return true;
            }
            return false;
        case EditField::kScaleX:
        case EditField::kScaleY:
        case EditField::kScaleZ:
            if (view.insert == nullptr) return false;

            switch (view.insert->scale_flag) {
                case 3: return false;
                case 2:
                    view.insert->scale_x = v;
                    view.insert->scale_y = v;
                    view.insert->scale_z = v;
                    return true;
                case 1:
                    if (f == EditField::kScaleX) return false;
                    if (f == EditField::kScaleY) view.insert->scale_y = v;
                    else view.insert->scale_z = v;
                    return true;
                default:
                    if (f == EditField::kScaleX) view.insert->scale_x = v;
                    else if (f == EditField::kScaleY) view.insert->scale_y = v;
                    else view.insert->scale_z = v;
                    return true;
            }

        case EditField::kImageWidth: if (view.wipeout) { view.wipeout->image_width = v; return true; } return false;
        case EditField::kImageHeight: if (view.wipeout) { view.wipeout->image_height = v; return true; } return false;
        case EditField::kBrightness: if (view.wipeout) { view.wipeout->brightness = ClampByte(v); return true; } return false;
        case EditField::kContrast: if (view.wipeout) { view.wipeout->contrast = ClampByte(v); return true; } return false;
        case EditField::kFade: if (view.wipeout) { view.wipeout->fade = ClampByte(v); return true; } return false;
        case EditField::kScale: if (view.mleader) { view.mleader->context_scale = v; return true; } return false;
        case EditField::kTextHeight: if (view.mleader) { view.mleader->mtext_height = v; return true; } return false;
        case EditField::kArrowSize: if (view.mleader) { view.mleader->ctx_arrow_size = v; return true; } return false;
        case EditField::kLandingGap: if (view.mleader) { view.mleader->landing_gap = v; return true; } return false;

        case EditField::kColumnWidth:
        case EditField::kRowHeight: {
            if (view.table == nullptr || index < 0) return false;
            const auto i = static_cast<std::size_t>(index);
            if (view.table->thick_form) {
                auto& body = view.table->thick;
                if (f == EditField::kColumnWidth) {
                    if (i >= body.columns.size()) return false;
                    body.columns[i].width = v;
                } else {
                    if (i >= body.rows.size()) return false;
                    body.rows[i].height = v;
                }
                return true;
            }
            auto& body = view.table->thin;
            if (f == EditField::kColumnWidth) {
                if (i >= body.col_widths.size()) return false;
                body.col_widths[i] = v;
            } else {
                if (i >= body.row_heights.size()) return false;
                body.row_heights[i] = v;
            }
            return true;
        }
        case EditField::kHorzMargin:
            if (view.table == nullptr) return false;
            return ApplyThinTableScalar(*view.table, 0x0000008u, &view.table->thin.horz_margin, v);
        case EditField::kVertMargin:
            if (view.table == nullptr) return false;
            return ApplyThinTableScalar(*view.table, 0x0000010u, &view.table->thin.vert_margin, v);
        case EditField::kTitleHeight:
            if (view.table == nullptr) return false;
            return ApplyThinTableScalar(*view.table, 0x0100000u, &view.table->thin.title_h, v);
        case EditField::kHeaderHeight:
            if (view.table == nullptr) return false;
            return ApplyThinTableScalar(*view.table, 0x0200000u, &view.table->thin.header_h, v);
        case EditField::kDataHeight:
            if (view.table == nullptr) return false;
            return ApplyThinTableScalar(*view.table, 0x0400000u, &view.table->thin.data_h, v);

        case EditField::kCorner0X: if (view.solid) { view.solid->corners[0].x = v; return true; } return false;
        case EditField::kCorner0Y: if (view.solid) { view.solid->corners[0].y = v; return true; } return false;
        case EditField::kCorner1X: if (view.solid) { view.solid->corners[1].x = v; return true; } return false;
        case EditField::kCorner1Y: if (view.solid) { view.solid->corners[1].y = v; return true; } return false;
        case EditField::kCorner2X: if (view.solid) { view.solid->corners[2].x = v; return true; } return false;
        case EditField::kCorner2Y: if (view.solid) { view.solid->corners[2].y = v; return true; } return false;
        case EditField::kCorner3X: if (view.solid) { view.solid->corners[3].x = v; return true; } return false;
        case EditField::kCorner3Y: if (view.solid) { view.solid->corners[3].y = v; return true; } return false;

        case EditField::kFieldLength:

            if (view.attrib_tail == nullptr) return false;
            view.attrib_tail->field_length = ClampI16(v);
            return true;
        case EditField::kFlags:

            if (view.attrib_tail == nullptr) return false;
            view.attrib_tail->flags = ClampByte(v);
            return true;
        case EditField::kLockPosition:

            if (view.attrib_tail == nullptr || !dwg::core::IsR2007Plus(version)) return false;
            view.attrib_tail->lock_position = (v != 0.0);
            return true;
        case EditField::kLockedInBlock:

            if (view.attrib_tail == nullptr || !dwg::core::IsR2010Plus(version)) return false;
            view.attrib_tail->locked_in_block = ClampByte(v);
            return true;
        case EditField::kMtextType:

            if (view.attrib_tail == nullptr || version < dwg::core::DwgVersion::kAc1032) {
                return false;
            }
            view.attrib_tail->mtext_type = ClampByte(v);
            return true;
        case EditField::kKeepDuplicate:

            if (view.attrib_tail == nullptr || !dwg::core::IsR2010Plus(version) ||
                type_code != kTypeAttDefFrameCode) {
                return false;
            }
            view.attrib_tail->keep_duplicate = ClampByte(v);
            return true;
    }
    return false;
}

bool StringKindOf(const std::string& name, StringFieldKind* out) {
    if (name == "text") { *out = StringFieldKind::kText; return true; }
    if (name == "tag") { *out = StringFieldKind::kTag; return true; }
    if (name == "prompt") { *out = StringFieldKind::kPrompt; return true; }
    if (name == "user_text") { *out = StringFieldKind::kUserText; return true; }
    if (name == "style_sheet") { *out = StringFieldKind::kStyleSheet; return true; }
    if (name == "ambient_name") { *out = StringFieldKind::kAmbientName; return true; }
    if (name == "ambient_book") { *out = StringFieldKind::kAmbientBook; return true; }
    if (name == "mleaderContentText") {
        *out = StringFieldKind::kMLeaderContentText;
        return true;
    }
    return false;
}

bool TryParseCellTextField(const std::string& name, int* out_row, int* out_col) {
    static constexpr char kPrefix[] = "cell_text.";
    constexpr std::size_t kPrefixLen = sizeof(kPrefix) - 1;
    if (name.rfind(kPrefix, 0) != 0) return false;
    const std::string rest = name.substr(kPrefixLen);
    const auto dot = rest.find('.');
    if (dot == std::string::npos) return false;
    const std::string r = rest.substr(0, dot);
    const std::string c = rest.substr(dot + 1);
    if (r.empty() || c.empty()) return false;

    const auto parse_small = [](const std::string& digits, int* out) {
        int acc = 0;
        for (const char ch : digits) {
            if (ch < '0' || ch > '9') return false;
            acc = acc * 10 + (ch - '0');
            if (acc > 1000000) return false;
        }
        *out = acc;
        return true;
    };
    int row = 0;
    int col = 0;
    if (!parse_small(r, &row) || !parse_small(c, &col)) return false;
    *out_row = row;
    *out_col = col;
    return true;
}

void SetTableCellValueText(dwg::core::objects::TableCadValue& v, const std::string& text,
                           bool r2007_plus) {
    if (v.data_type == 0) v.data_type = 4;
    if (v.data_type == 4 || v.data_type == 0x200) {
        v.bytes.clear();
        if (r2007_plus) {
            const std::wstring wide = dwg::core::Utf8ToWide(text);
            v.bytes.reserve((wide.size() + 1) * 2);
            for (const wchar_t ch : wide) {
                const std::uint16_t unit = static_cast<std::uint16_t>(ch);
                v.bytes.push_back(static_cast<std::uint8_t>(unit & 0xFFu));
                v.bytes.push_back(static_cast<std::uint8_t>((unit >> 8) & 0xFFu));
            }
            v.bytes.push_back(0);
            v.bytes.push_back(0);
        } else {
            v.bytes.assign(text.begin(), text.end());
            v.bytes.push_back(0);
        }
        v.value_300 = text;
        v.value_302 = text;
        return;
    }
    v.value_300 = text;
    v.value_302 = text;
}

bool ApplyCellText(const dwg::core::objects::GeometryEditView& view, const PendingString& s) {
    if (view.table == nullptr || s.row < 0 || s.col < 0) {
        std::cerr << "DBG-CELL-FAIL null r=" << s.row << " c=" << s.col << "\n";
        return false;
    }
    auto& t = *view.table;
    if (!t.thick_form) {
        auto& body = t.thin;
        if (body.cols <= 0 || s.row >= body.rows || s.col >= body.cols) {
            std::cerr << "DBG-CELL-FAIL thin-bounds r=" << s.row << " c=" << s.col
                      << " rows=" << body.rows << " cols=" << body.cols << "\n";
            return false;
        }
        auto& cell = body.cells[static_cast<std::size_t>(s.row) * body.cols + s.col];

        if (cell.type != 1) cell.type = 1;
        if (t.r2007_plus) {
            SetTableCellValueText(cell.value, s.value, true);
        } else {
            cell.text = s.value;
        }
        return true;
    }
    if (s.row >= static_cast<int>(t.thick.rows.size())) {
        std::cerr << "DBG-CELL-FAIL thick-bounds r=" << s.row << " c=" << s.col
                  << " rows=" << t.thick.rows.size() << "\n";
        return false;
    }
    auto& row = t.thick.rows[static_cast<std::size_t>(s.row)];
    if (s.col >= static_cast<int>(row.cells.size())) {
        std::cerr << "DBG-CELL-FAIL thick-col r=" << s.row << " c=" << s.col
                  << " cols=" << row.cells.size() << "\n";
        return false;
    }
    auto& cell = row.cells[static_cast<std::size_t>(s.col)];
    for (auto& content : cell.contents) {
        if (content.content_type == 1) {
            SetTableCellValueText(content.value, s.value, true);
            return true;
        }
    }

    dwg::core::objects::TableCellContentValue text_content;
    text_content.content_type = 1;
    SetTableCellValueText(text_content.value, s.value, true);
    cell.contents.push_back(std::move(text_content));
    return true;
}

bool ApplyString(const dwg::core::objects::GeometryEditView& view, std::int16_t type_code,
                 const PendingString& s, dwg::core::DwgVersion version) {
    const StringFieldKind kind = s.kind;
    const std::string& v = s.value;
    switch (kind) {
        case StringFieldKind::kText:
            if (view.text != nullptr) { view.text->value = v; return true; }
            if (view.mtext != nullptr) { view.mtext->value = v; return true; }
            return false;
        case StringFieldKind::kTag:

            if (view.attrib_tail != nullptr) { view.attrib_tail->tag = v; return true; }
            return false;
        case StringFieldKind::kPrompt:

            if (view.attrib_tail != nullptr && type_code == kTypeAttDefFrameCode) {
                view.attrib_tail->prompt = v;
                return true;
            }
            return false;
        case StringFieldKind::kUserText:
            if (view.dimension != nullptr) { view.dimension->user_text = v; return true; }
            return false;
        case StringFieldKind::kStyleSheet:
            if (view.viewport != nullptr) { view.viewport->style_sheet = v; return true; }
            return false;
        case StringFieldKind::kAmbientName:
        case StringFieldKind::kAmbientBook: {

            if (view.viewport == nullptr || !dwg::core::IsR2007Plus(version)) return false;
            auto& amb = view.viewport->ambient;
            if (kind == StringFieldKind::kAmbientName) {
                amb.name = v;
                amb.has_name = true;
            } else {
                amb.book = v;
                amb.has_book = true;
            }

            amb.flag = static_cast<std::uint8_t>((amb.has_name ? 1 : 0) |
                                                 (amb.has_book ? 2 : 0));
            return true;
        }
        case StringFieldKind::kCellText:
            return ApplyCellText(view, s);
        case StringFieldKind::kMLeaderContentText:

            if (view.mleader == nullptr || !view.mleader->has_text_content) return false;
            view.mleader->content_text = v;
            return true;
    }
    return false;
}

dwg::core::format::ClassTable ParseClassesForEdits(std::span<const std::uint8_t> source,
                                                   dwg::core::DwgVersion version,
                                                   dwg::core::Diagnostics& diags) {
    using dwg::core::DwgVersion;
    using dwg::core::format::ClassTable;
    using dwg::core::format::ContainerR2000;
    using dwg::core::format::ContainerR2004;
    using dwg::core::format::ContainerR2007;
    if (version == DwgVersion::kAc1015) {
        const auto container = ContainerR2000::TryParse(source, diags);
        if (!container) return ClassTable{};

        for (const auto& s : container->Sections()) {
            if ((s.Name() == "AcDb:Classes" || s.Name() == "Classes") && !s.Data().empty()) {
                return ClassTable::Parse(s.Data(), DwgVersion::kAc1015);
            }
        }
        return ClassTable{};
    }
    if (version == DwgVersion::kAc1021) {
        const auto container = ContainerR2007::TryParse(source, diags);
        if (!container) return ClassTable{};
        const auto classes = container->ReadSection(source, "AcDb:Classes", diags);
        if (!classes || classes->Data().empty()) return ClassTable{};
        return ClassTable::Parse(classes->Data(), DwgVersion::kAc1021);
    }
    const auto container = ContainerR2004::TryParse(source, version, diags);
    if (!container) return ClassTable{};
    const auto* classes = container->FindSection("AcDb:Classes");
    if (classes == nullptr || classes->Data().empty()) return ClassTable{};
    return ClassTable::Parse(classes->Data(), version);
}

bool ApplyVertexOps(dwg::core::objects::LwPolylineGeometry& g,
                    const std::vector<dwg::api::VertexEditOp>& ops, std::string* why) {
    const auto fail = [why](std::string message) {
        if (why != nullptr) *why = std::move(message);
        return false;
    };
    for (const auto& op : ops) {
        auto& pts = g.points;
        if (op.kind == dwg::api::VertexEditOp::Kind::kSetClosed) {

            if (op.closed) {
                g.flag |= 512;
            } else {
                g.flag &= static_cast<std::uint16_t>(~512);
            }
            continue;
        }
        if (op.kind == dwg::api::VertexEditOp::Kind::kInsert) {
            if (op.index < 0 || static_cast<std::size_t>(op.index) > pts.size()) {
                return fail("插入顶点序号越界（合法 0.." + std::to_string(pts.size()) +
                            "，得 " + std::to_string(op.index) + "）");
            }
            const std::size_t i = static_cast<std::size_t>(op.index);
            pts.insert(pts.begin() + static_cast<std::ptrdiff_t>(i),
                       dwg::core::Vec2{op.x, op.y});

            const std::size_t old_n = pts.size() - 1;
            if (g.bulges.size() == old_n) {
                g.bulges.insert(g.bulges.begin() + static_cast<std::ptrdiff_t>(i), op.bulge);
            } else if (!g.bulges.empty()) {
                return fail("凸度尾表与顶点数不合（旧顶点 " + std::to_string(old_n) +
                            "，凸度 " + std::to_string(g.bulges.size()) + "），拒绝插点");
            } else if (std::fabs(op.bulge) > 1e-12) {

                g.bulges.assign(old_n, 0.0);
                g.flag |= 16;
                g.bulges.insert(g.bulges.begin() + static_cast<std::ptrdiff_t>(i), op.bulge);
            }
            const bool widths_parallel =
                g.start_widths.size() == old_n && g.end_widths.size() == old_n;
            const bool want_width =
                std::fabs(op.start_width) > 1e-12 || std::fabs(op.end_width) > 1e-12;
            if (widths_parallel) {
                g.start_widths.insert(g.start_widths.begin() + static_cast<std::ptrdiff_t>(i),
                                      op.start_width);
                g.end_widths.insert(g.end_widths.begin() + static_cast<std::ptrdiff_t>(i),
                                    op.end_width);
            } else if (!g.start_widths.empty() || !g.end_widths.empty()) {

                return fail("宽尾表与顶点数不合（旧顶点 " + std::to_string(old_n) +
                            "，起宽 " + std::to_string(g.start_widths.size()) + " / 终宽 " +
                            std::to_string(g.end_widths.size()) + "），拒绝插点");
            } else if (want_width) {

                g.start_widths.assign(old_n, 0.0);
                g.end_widths.assign(old_n, 0.0);
                g.flag |= 32;
                g.start_widths.insert(g.start_widths.begin() + static_cast<std::ptrdiff_t>(i),
                                      op.start_width);
                g.end_widths.insert(g.end_widths.begin() + static_cast<std::ptrdiff_t>(i),
                                    op.end_width);
            }
            if (g.vertex_ids.size() == old_n) {
                g.vertex_ids.insert(g.vertex_ids.begin() + static_cast<std::ptrdiff_t>(i), 0);
            }
        } else if (op.kind == dwg::api::VertexEditOp::Kind::kRemove) {
            if (pts.size() <= 2) {
                return fail("删除顶点后不足 2 枚（多段线无点即无几何，宁拒不写）");
            }
            if (op.index < 0 || static_cast<std::size_t>(op.index) >= pts.size()) {
                return fail("删除顶点序号越界（合法 0.." + std::to_string(pts.size() - 1) +
                            "，得 " + std::to_string(op.index) + "）");
            }
            const std::size_t i = static_cast<std::size_t>(op.index);
            const std::size_t old_n = pts.size();
            if ((!g.start_widths.empty() || !g.end_widths.empty()) &&
                (g.start_widths.size() != old_n || g.end_widths.size() != old_n)) {
                return fail("宽尾表与顶点数不合（旧顶点 " + std::to_string(old_n) +
                            "，起宽 " + std::to_string(g.start_widths.size()) + " / 终宽 " +
                            std::to_string(g.end_widths.size()) + "），拒绝删点");
            }
            pts.erase(pts.begin() + static_cast<std::ptrdiff_t>(i));
            if (g.bulges.size() == old_n && i < g.bulges.size()) {
                g.bulges.erase(g.bulges.begin() + static_cast<std::ptrdiff_t>(i));
            }
            if (g.start_widths.size() == old_n && g.end_widths.size() == old_n &&
                i < g.start_widths.size()) {
                g.start_widths.erase(g.start_widths.begin() + static_cast<std::ptrdiff_t>(i));
                g.end_widths.erase(g.end_widths.begin() + static_cast<std::ptrdiff_t>(i));
            }
            if (g.vertex_ids.size() == old_n && i < g.vertex_ids.size()) {
                g.vertex_ids.erase(g.vertex_ids.begin() + static_cast<std::ptrdiff_t>(i));
            }
        } else {
            return fail("未知顶点编辑操作（只接 insert/remove/set_closed）");
        }
    }
    return true;
}

bool ApplyTransformToView(const dwg::core::objects::GeometryEditView& view, double m11,
                          double m12, double m21, double m22, double ox, double oy,
                          std::string* why) {
    const double det = m11 * m22 - m12 * m21;
    const double mag =
        std::max({1.0, std::fabs(m11), std::fabs(m12), std::fabs(m21), std::fabs(m22)});
    const double eps = 1e-9 * mag;
    if (std::fabs(m11 - m22) > eps || std::fabs(m12 + m21) > eps || det <= 0.0) {
        if (why != nullptr)
            *why = "transformEntity 仅接受相似变换（m11==m22、m12==−m21、det>0）";
        return false;
    }
    const double k = std::sqrt(det);
    const double theta = std::atan2(m21, m11);
    const bool rotating = std::fabs(theta) > 1e-12;
    if (std::fabs(k - 1.0) <= 1e-12 && !rotating && std::fabs(ox) <= 1e-12 &&
        std::fabs(oy) <= 1e-12) {
        if (why != nullptr) *why = "transformEntity 恒等变换被拒（无动作，C# 同口径）";
        return false;
    }

    const auto tp = [&](double x, double y) {
        return std::pair<double, double>{m11 * x + m12 * y + ox, m21 * x + m22 * y + oy};
    };

    const auto rot_dir = [&](double dx, double dy) {
        const double c = m11 / k, s = m21 / k;
        return std::pair<double, double>{c * dx - s * dy, s * dx + c * dy};
    };

    if (view.line != nullptr) {
        auto [sx, sy] = tp(view.line->start.x, view.line->start.y);
        auto [ex, ey] = tp(view.line->end.x, view.line->end.y);
        view.line->start.x = sx; view.line->start.y = sy;
        view.line->end.x = ex;   view.line->end.y = ey;
        return true;
    }
    if (view.circle != nullptr) {
        auto [cx, cy] = tp(view.circle->center.x, view.circle->center.y);
        view.circle->center.x = cx; view.circle->center.y = cy;
        view.circle->radius *= k;
        return true;
    }
    if (view.arc != nullptr) {
        auto [cx, cy] = tp(view.arc->center.x, view.arc->center.y);
        view.arc->center.x = cx; view.arc->center.y = cy;
        view.arc->radius *= k;
        view.arc->start_angle += theta;
        view.arc->end_angle += theta;
        return true;
    }
    if (view.ellipse != nullptr) {
        auto [cx, cy] = tp(view.ellipse->center.x, view.ellipse->center.y);
        view.ellipse->center.x = cx; view.ellipse->center.y = cy;

        const double ax = m11 * view.ellipse->major_axis.x + m12 * view.ellipse->major_axis.y;
        const double ay = m21 * view.ellipse->major_axis.x + m22 * view.ellipse->major_axis.y;
        view.ellipse->major_axis.x = ax; view.ellipse->major_axis.y = ay;
        view.ellipse->start_angle += theta;
        view.ellipse->end_angle += theta;
        return true;
    }
    if (view.point != nullptr) {
        auto [px, py] = tp(view.point->position.x, view.point->position.y);
        view.point->position.x = px; view.point->position.y = py;
        return true;
    }
    if (view.text != nullptr) {
        auto [ix, iy] = tp(view.text->insertion_x, view.text->insertion_y);
        view.text->insertion_x = ix; view.text->insertion_y = iy;
        if ((view.text->data_flags & 2u) == 0u) {
            auto [ax, ay] = tp(view.text->alignment_x, view.text->alignment_y);
            view.text->alignment_x = ax; view.text->alignment_y = ay;
        }
        view.text->height *= k;
        if (rotating) {
            view.text->rotation += theta;
            view.text->data_flags = static_cast<std::uint8_t>(view.text->data_flags & ~8u);
        }
        return true;
    }
    if (view.mtext != nullptr) {
        auto [ix, iy] = tp(view.mtext->insertion.x, view.mtext->insertion.y);
        view.mtext->insertion.x = ix; view.mtext->insertion.y = iy;
        if (rotating) {
            auto [dx, dy] = rot_dir(view.mtext->x_axis_dir.x, view.mtext->x_axis_dir.y);
            view.mtext->x_axis_dir.x = dx; view.mtext->x_axis_dir.y = dy;
        }
        view.mtext->text_height *= k;
        view.mtext->rect_width *= k;
        view.mtext->extents_height *= k;
        view.mtext->extents_width *= k;
        return true;
    }
    if (view.insert != nullptr) {
        auto [px, py] = tp(view.insert->position.x, view.insert->position.y);
        view.insert->position.x = px; view.insert->position.y = py;
        if (view.insert->scale_flag == 3) {
            if (std::fabs(k - 1.0) > 1e-12) {

                view.insert->scale_x = k;
                view.insert->scale_y = k;
                view.insert->scale_z = k;
                view.insert->scale_flag = 2;
            }
        } else {
            view.insert->scale_x *= k;
            view.insert->scale_y *= k;
            view.insert->scale_z *= k;
        }
        view.insert->rotation += theta;
        return true;
    }
    if (view.lw_polyline != nullptr) {
        for (auto& p : view.lw_polyline->points) {
            auto [px, py] = tp(p.x, p.y);
            p.x = px; p.y = py;
        }
        if ((view.lw_polyline->flag & 4) != 0) view.lw_polyline->constant_width *= k;
        for (auto& w : view.lw_polyline->start_widths) w *= k;
        for (auto& w : view.lw_polyline->end_widths) w *= k;
        return true;
    }
    if (view.vertex2d != nullptr) {
        auto [px, py] = tp(view.vertex2d->position.x, view.vertex2d->position.y);
        view.vertex2d->position.x = px; view.vertex2d->position.y = py;
        return true;
    }
    if (view.wipeout != nullptr) {
        auto [px, py] = tp(view.wipeout->insert_point.x, view.wipeout->insert_point.y);
        view.wipeout->insert_point.x = px; view.wipeout->insert_point.y = py;
        view.wipeout->image_width *= k;
        view.wipeout->image_height *= k;
        return true;
    }
    if (view.table != nullptr) {
        auto [px, py] = tp(view.table->ins_x, view.table->ins_y);
        view.table->ins_x = px; view.table->ins_y = py;
        if (rotating) view.table->rotation += theta;
        if (view.table->thick_form) {
            for (auto& c : view.table->thick.columns) c.width *= k;
            for (auto& r : view.table->thick.rows) r.height *= k;
        } else {
            for (auto& w : view.table->thin.col_widths) w *= k;
            for (auto& h : view.table->thin.row_heights) h *= k;
            view.table->thin.horz_margin *= k;
            view.table->thin.vert_margin *= k;
        }
        return true;
    }
    if (view.modeler_geometry != nullptr) {

        if (std::fabs(k - 1.0) > 1e-12 || rotating) {
            if (why != nullptr)
                *why = "transformEntity：ACIS 三族（Region/Solid3d/Body）只接纯平移"
                       "（wireframe 点面）——旋转/等比另案";
            return false;
        }
        auto [nx, ny] = tp(view.modeler_geometry->px, view.modeler_geometry->py);
        view.modeler_geometry->px = nx;
        view.modeler_geometry->py = ny;
        return true;
    }
    if (why != nullptr)
        *why = "transformEntity：该族无已接管的几何视图（几何在别帧或本票未开放）";
    return false;
}

}
