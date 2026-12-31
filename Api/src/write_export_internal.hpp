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
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "dwg/api/write_export.hpp"
#include "dwg/core/diagnostics.hpp"
#include "dwg/core/format/class_table.hpp"
#include "dwg/core/version.hpp"
#include "dwg/core/objects/object_stream_edit.hpp"

namespace dwg::core {
namespace objects {
struct LwPolylineGeometry;
}
}

namespace dwg::api {

[[nodiscard]] std::optional<dwg::core::objects::GeometryEditMap> BuildGeometryEditMap(
    const std::vector<EntityGeometryEdit>& edits, dwg::core::DwgVersion version,
    std::string* error);

inline constexpr const char* kEditLengthHint =
    "（提示：各版本腿均已支持变长改值，失败与帧长无关——请核对字段与实体族"
    "是否匹配、该实体帧是否可解）";

inline std::string Hex64(std::uint64_t v) {
    static const char* kDigits = "0123456789ABCDEF";
    std::string s;
    do {
        s.insert(s.begin(), kDigits[v & 0xF]);
        v >>= 4;
    } while (v != 0);
    return s;
}

enum class EditField {
    kStartX, kStartY, kStartZ,
    kEndX, kEndY, kEndZ,
    kCenterX, kCenterY, kCenterZ,
    kRadius,

    kClosed,

    kElevation,

    kConstantWidth, kThickness,
    kStartAngle, kEndAngle,
    kMajorX, kMajorY, kMajorZ,
    kAxisRatio,
    kPositionX, kPositionY, kPositionZ,
kHeight, kRotation, kWidthFactor, kRectWidth,
    kAlignmentX, kAlignmentY,

    kJustify, kAttachment,
    kScaleX, kScaleY, kScaleZ,

    kImageWidth, kImageHeight,
    kBrightness, kContrast, kFade,
    kScale, kTextHeight, kArrowSize, kLandingGap,

    kColumnWidth, kRowHeight,
    kHorzMargin, kVertMargin,
    kTitleHeight, kHeaderHeight, kDataHeight,

    kCorner0X, kCorner0Y, kCorner1X, kCorner1Y,
    kCorner2X, kCorner2Y, kCorner3X, kCorner3Y,

    kFieldLength, kFlags, kLockPosition, kLockedInBlock, kMtextType, kKeepDuplicate,
};

struct FieldSpec {
    const char* name;
    EditField field;
};

inline constexpr FieldSpec kFieldTable[] = {
    {"start.x", EditField::kStartX},       {"start.y", EditField::kStartY},
    {"start.z", EditField::kStartZ},       {"end.x", EditField::kEndX},
    {"end.y", EditField::kEndY},           {"end.z", EditField::kEndZ},
    {"center.x", EditField::kCenterX},     {"center.y", EditField::kCenterY},
    {"center.z", EditField::kCenterZ},     {"radius", EditField::kRadius},

    {"closed", EditField::kClosed},

    {"elevation", EditField::kElevation},

    {"constant_width", EditField::kConstantWidth}, {"thickness", EditField::kThickness},
    {"start_angle", EditField::kStartAngle}, {"end_angle", EditField::kEndAngle},
    {"major_axis.x", EditField::kMajorX},  {"major_axis.y", EditField::kMajorY},
    {"major_axis.z", EditField::kMajorZ},  {"axis_ratio", EditField::kAxisRatio},
    {"position.x", EditField::kPositionX}, {"position.y", EditField::kPositionY},
    {"position.z", EditField::kPositionZ},
    {"height", EditField::kHeight},        {"rotation", EditField::kRotation},
    {"width_factor", EditField::kWidthFactor}, {"rect_width", EditField::kRectWidth},
    {"alignment.x", EditField::kAlignmentX}, {"alignment.y", EditField::kAlignmentY},
    {"justify", EditField::kJustify}, {"attachment", EditField::kAttachment},
    {"scale.x", EditField::kScaleX},       {"scale.y", EditField::kScaleY},
    {"scale.z", EditField::kScaleZ},

    {"image_width", EditField::kImageWidth}, {"image_height", EditField::kImageHeight},
    {"brightness", EditField::kBrightness},  {"contrast", EditField::kContrast},
    {"fade", EditField::kFade},
    {"scale", EditField::kScale},            {"text_height", EditField::kTextHeight},
    {"arrow_size", EditField::kArrowSize},   {"landing_gap", EditField::kLandingGap},

    {"horz_margin", EditField::kHorzMargin}, {"vert_margin", EditField::kVertMargin},
    {"title_height", EditField::kTitleHeight},
    {"header_height", EditField::kHeaderHeight},
    {"data_height", EditField::kDataHeight},

    {"corner0.x", EditField::kCorner0X}, {"corner0.y", EditField::kCorner0Y},
    {"corner1.x", EditField::kCorner1X}, {"corner1.y", EditField::kCorner1Y},
    {"corner2.x", EditField::kCorner2X}, {"corner2.y", EditField::kCorner2Y},
    {"corner3.x", EditField::kCorner3X}, {"corner3.y", EditField::kCorner3Y},

    {"field_length", EditField::kFieldLength}, {"flags", EditField::kFlags},
    {"lock_position", EditField::kLockPosition},
    {"locked_in_block", EditField::kLockedInBlock},
    {"mtext_type", EditField::kMtextType},
    {"keep_duplicate", EditField::kKeepDuplicate},
};

enum class StringFieldKind {
    kText, kTag, kPrompt, kUserText, kStyleSheet, kAmbientName, kAmbientBook, kCellText,
    kMLeaderContentText
};

struct PendingString {
    StringFieldKind kind = StringFieldKind::kText;
    std::string value;
    int row = -1;
    int col = -1;
};

bool StringKindOf(const std::string& name, StringFieldKind* out);

bool TryParseCellTextField(const std::string& name, int* out_row, int* out_col);

bool ApplyScalar(const dwg::core::objects::GeometryEditView& view, EditField f, double v,
                 bool allow_resize, int index, std::int16_t type_code,
                 dwg::core::DwgVersion version);

bool ApplyString(const dwg::core::objects::GeometryEditView& view, std::int16_t type_code,
                 const PendingString& s, dwg::core::DwgVersion version);

bool ApplyTransformToView(const dwg::core::objects::GeometryEditView& view, double m11,
                          double m12, double m21, double m22, double ox, double oy,
                          std::string* why);

bool ApplyVertexOps(dwg::core::objects::LwPolylineGeometry& g,
                    const std::vector<VertexEditOp>& ops, std::string* why);

dwg::core::format::ClassTable ParseClassesForEdits(
    std::span<const std::uint8_t> source, dwg::core::DwgVersion version,
    dwg::core::Diagnostics& diags);

enum class Polyline2dCascade { kNotApplicable, kOk, kFailed };

Polyline2dCascade ApplyPolyline2dVertexEdits(
    const std::vector<std::uint8_t>& source, dwg::core::DwgVersion version,
    const std::vector<EntityGeometryEdit>& edits, dwg::core::Diagnostics& diags,
    std::vector<std::uint64_t>* edited_handles, std::vector<std::uint8_t>* out_content,
    std::string* why);

}
