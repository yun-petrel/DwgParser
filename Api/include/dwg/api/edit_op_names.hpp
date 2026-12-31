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

namespace dwg::api {

namespace op_names {
inline constexpr const char* kSetText = "setText";
inline constexpr const char* kSetAttrib = "setAttrib";
inline constexpr const char* kSetLayer = "setLayer";
inline constexpr const char* kSetLayerFlags = "setLayerFlags";
inline constexpr const char* kSetGeometry = "setGeometry";
inline constexpr const char* kSetTableCell = "setTableCell";
inline constexpr const char* kDelete = "delete";
inline constexpr const char* kTransformEntity = "transformEntity";
inline constexpr const char* kAddLine = "addLine";
inline constexpr const char* kAddCircle = "addCircle";
inline constexpr const char* kAddArc = "addArc";
inline constexpr const char* kAddEllipse = "addEllipse";
inline constexpr const char* kAddPoint = "addPoint";
inline constexpr const char* kAddSolid = "addSolid";
inline constexpr const char* kAddPolyline = "addPolyline";
inline constexpr const char* kAddLeader = "addLeader";
inline constexpr const char* kAddSpline = "addSpline";
inline constexpr const char* kAddTolerance = "addTolerance";
inline constexpr const char* kAddHatchSolid = "addHatchSolid";
inline constexpr const char* kAddHatchPattern = "addHatchPattern";
inline constexpr const char* kAddHatchPatternRings = "addHatchPatternRings";
inline constexpr const char* kAddMText = "addMText";
inline constexpr const char* kAddText = "addText";
inline constexpr const char* kAddDimension = "addDimension";
inline constexpr const char* kAddBlockReference = "addBlockReference";
inline constexpr const char* kAddBlockDefinition = "addBlockDefinition";
inline constexpr const char* kSetTableRowCount = "setTableRowCount";
inline constexpr const char* kAddTableEmptyRows = "addTableEmptyRows";
inline constexpr const char* kRemoveTableRowsAt = "removeTableRowsAt";
inline constexpr const char* kAddTableEmptyColumns = "addTableEmptyColumns";
inline constexpr const char* kTransplantTable = "transplantTable";
inline constexpr const char* kAddTableClone = "addTableClone";
inline constexpr const char* kFitView = "fitView";
inline constexpr const char* kAddLayout = "addLayout";
inline constexpr const char* kRenameLayout = "renameLayout";
inline constexpr const char* kDeleteLayout = "deleteLayout";

inline constexpr const char* kSetColor = "setColor";
inline constexpr const char* kSetLinetype = "setLinetype";
inline constexpr const char* kSetLineWeight = "setLineWeight";
inline constexpr const char* kSetDimStyle = "setDimStyle";
inline constexpr const char* kSetTextStyle = "setTextStyle";
inline constexpr const char* kSetTableStyle = "setTableStyle";
inline constexpr const char* kSetLayerColor = "setLayerColor";
inline constexpr const char* kSetLayerLinetype = "setLayerLinetype";
inline constexpr const char* kAddLayer = "addLayer";
inline constexpr const char* kDeleteLayer = "deleteLayer";
inline constexpr const char* kDeleteBlock = "deleteBlock";

inline constexpr const char* kRenameLayer = "renameLayer";
inline constexpr const char* kRenameTextStyle = "renameTextStyle";
inline constexpr const char* kRenameDimStyle = "renameDimStyle";
inline constexpr const char* kRenameTableStyle = "renameTableStyle";
inline constexpr const char* kRenameBlock = "renameBlock";
inline constexpr const char* kRenameLinetype = "renameLinetype";
}

}
