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
}

}
