#include "dwg/core/objects/edit_ops.hpp"

namespace dwg::core::objects {

const char* EditOpName(EditOp::Kind kind) noexcept {
    switch (kind) {
        case EditOp::Kind::kDelete: return "delete";
        case EditOp::Kind::kAddLine: return "addLine";
        case EditOp::Kind::kAddCircle: return "addCircle";
        case EditOp::Kind::kAddArc: return "addArc";
        case EditOp::Kind::kAddEllipse: return "addEllipse";
        case EditOp::Kind::kAddPoint: return "addPoint";
        case EditOp::Kind::kAddMText: return "addMText";
        case EditOp::Kind::kAddText: return "addText";

        case EditOp::Kind::kSetText: return "setText";
        case EditOp::Kind::kSetAttrib: return "setAttrib";
        case EditOp::Kind::kTransformEntity: return "transformEntity";

        case EditOp::Kind::kSetLayer: return "setLayer";
        case EditOp::Kind::kSetLayerFlags: return "setLayerFlags";
        case EditOp::Kind::kSetGeometry: return "setGeometry";
        case EditOp::Kind::kSetTableCell: return "setTableCell";
        case EditOp::Kind::kAddSolid: return "addSolid";
        case EditOp::Kind::kAddPolyline: return "addPolyline";
        case EditOp::Kind::kAddLeader: return "addLeader";
        case EditOp::Kind::kAddSpline: return "addSpline";
        case EditOp::Kind::kAddTolerance: return "addTolerance";
        case EditOp::Kind::kAddHatchSolid: return "addHatchSolid";
        case EditOp::Kind::kAddHatchPattern: return "addHatchPattern";
        case EditOp::Kind::kAddHatchPatternRings: return "addHatchPatternRings";
        case EditOp::Kind::kAddDimension: return "addDimension";
        case EditOp::Kind::kAddBlockReference: return "addBlockReference";
        case EditOp::Kind::kAddBlockDefinition: return "addBlockDefinition";
        case EditOp::Kind::kSetTableRowCount: return "setTableRowCount";
        case EditOp::Kind::kAddTableEmptyRows: return "addTableEmptyRows";
        case EditOp::Kind::kRemoveTableRowsAt: return "removeTableRowsAt";
        case EditOp::Kind::kAddTableEmptyColumns: return "addTableEmptyColumns";
        case EditOp::Kind::kTransplantTable: return "transplantTable";
        case EditOp::Kind::kAddTableClone: return "addTableClone";
        case EditOp::Kind::kFitView: return "fitView";
        case EditOp::Kind::kAddLayout: return "addLayout";
        case EditOp::Kind::kRenameLayout: return "renameLayout";
        case EditOp::Kind::kDeleteLayout: return "deleteLayout";

        case EditOp::Kind::kSetColor: return "setColor";
        case EditOp::Kind::kSetLinetype: return "setLinetype";
        case EditOp::Kind::kSetLineWeight: return "setLineWeight";
        case EditOp::Kind::kSetDimStyle: return "setDimStyle";
        case EditOp::Kind::kSetTextStyle: return "setTextStyle";
        case EditOp::Kind::kSetTableStyle: return "setTableStyle";
        case EditOp::Kind::kSetLayerColor: return "setLayerColor";
        case EditOp::Kind::kSetLayerLinetype: return "setLayerLinetype";
        case EditOp::Kind::kAddLayer: return "addLayer";

        case EditOp::Kind::kRenameLayer: return "renameLayer";
        case EditOp::Kind::kRenameTextStyle: return "renameTextStyle";
        case EditOp::Kind::kRenameDimStyle: return "renameDimStyle";
        case EditOp::Kind::kRenameTableStyle: return "renameTableStyle";
        case EditOp::Kind::kRenameBlock: return "renameBlock";
        case EditOp::Kind::kRenameLinetype: return "renameLinetype";

        case EditOp::Kind::kDeleteLayer: return "deleteLayer";
        case EditOp::Kind::kDeleteBlock: return "deleteBlock";
    }
    return "unknown";
}

}
