#include "dwg/core/model/entity.hpp"

#include "dwg/core/model/entity_visitor.hpp"

#include <iomanip>
#include <sstream>

namespace dwg::core {

void Entity::Accept(EntityVisitor& visitor) const { visitor.Visit(*this); }

void Entity::Accept(MutableEntityVisitor& visitor) { visitor.Visit(*this); }

std::string_view EntityTypeName(EntityType type) noexcept {
    switch (type) {
        case EntityType::kUnknown: return "Unknown";
        case EntityType::kLine: return "Line";
        case EntityType::kCircle: return "Circle";
        case EntityType::kArc: return "Arc";
        case EntityType::kPoint: return "Point";
        case EntityType::kEllipse: return "Ellipse";
        case EntityType::kLwPolyline: return "LwPolyline";
        case EntityType::kPolyline2d: return "Polyline2D";
        case EntityType::kVertex2d: return "Vertex2D";
        case EntityType::kPolyline3d: return "Polyline3D";
        case EntityType::kVertex3d: return "Vertex3D";
        case EntityType::kSpline: return "Spline";
        case EntityType::kShape: return "Shape";
        case EntityType::kText: return "Text";
        case EntityType::kAttDef: return "AttDef";
        case EntityType::kAttrib: return "Attrib";
        case EntityType::kMText: return "MText";
        case EntityType::kInsert: return "Insert";
        case EntityType::kSolid: return "Solid";
        case EntityType::kTrace: return "Trace";
        case EntityType::kFace3d: return "3dFace";
        case EntityType::kHatch: return "Hatch";
        case EntityType::kDimension: return "Dimension";
        case EntityType::kLeader: return "Leader";
        case EntityType::kMLeader: return "MLeader";
        case EntityType::kViewport: return "Viewport";
        case EntityType::kTable: return "Table";
        case EntityType::kTableContent: return "TableContent";
        case EntityType::kTableGeometry: return "TableGeometry";
        case EntityType::kScale: return "Scale";
        case EntityType::kVisualStyle: return "VisualStyle";
        case EntityType::kSortentsTable: return "SortentsTable";
        case EntityType::kXRecord: return "XRecord";
        case EntityType::kDictionaryWdflt: return "DictionaryWdflt";
        case EntityType::kDictionaryVar: return "DictionaryVar";
        case EntityType::kDimAssoc: return "DimAssoc";
        case EntityType::kDictionary: return "Dictionary";
        case EntityType::kPlaceholder: return "Placeholder";
        case EntityType::kTableStyle: return "TableStyle";
        case EntityType::kMLeaderStyle: return "MLeaderStyle";
        case EntityType::kMaterial: return "Material";
        case EntityType::kCellStyleMap: return "CellStyleMap";
        case EntityType::kSectionViewStyle: return "SectionViewStyle";
        case EntityType::kDetailViewStyle: return "DetailViewStyle";
        case EntityType::kRegion: return "Region";
        case EntityType::kSolid3d: return "Solid3d";
        case EntityType::kBody: return "Body";
        case EntityType::kWipeout: return "Wipeout";
        case EntityType::kRay: return "Ray";
        case EntityType::kXLine: return "XLine";
        case EntityType::kMLine: return "Mline";
        case EntityType::kTolerance: return "Tolerance";
        case EntityType::kBlock: return "Block";
        case EntityType::kEndBlk: return "EndBlk";
        case EntityType::kSeqEnd: return "SeqEnd";
        case EntityType::kSymbolTableControl: return "SymbolTableControl";
        case EntityType::kLayerRecord: return "Layer";
        case EntityType::kBlockHeaderRecord: return "BlockHeader";
        case EntityType::kLtypeRecord: return "Ltype";
        case EntityType::kStyleRecord: return "Style";
        case EntityType::kDimStyleRecord: return "Dimstyle";
        case EntityType::kLayoutRecord: return "Layout";
        case EntityType::kVportRecord: return "Vport";
        case EntityType::kAppidRecord: return "Appid";
        case EntityType::kMLineStyleRecord: return "MlineStyle";
        case EntityType::kMLeaderObjectContextData: return "MLeaderObjectContextData";
        case EntityType::kMesh: return "Mesh";
    }
    return "Unknown";
}

std::string Entity::Describe() const {
    std::ostringstream os;
    os << TypeName() << " h=0x" << std::hex << std::uppercase << handle_;
    return os.str();
}

EditStatus Entity::Apply(const edit::EditCommand& command) {
    using K = edit::EditCommandKind;
    switch (command.kind) {
        case K::kTranslate:
            return Translate(command.vector);
        case K::kMoveGrip:
            return MoveGrip(command.grip_index, command.vector);
        case K::kSetColorIndex:
            properties_.SetColorIndex(command.color_index);

            MarkModelEdited();
            return EditStatus::Success();
        case K::kTransform: {

            if (!command.matrix.IsInvertible())
                return EditStatus::Fail(
                    "变换矩阵不可逆（行列式为 0 或非有限），无法撤销 ⇒ 拒绝执行");
            return Transform(command.matrix);
        }
        case K::kSetScalar:

            if (IsCommonScalarKey(command.key)) {

                if (!(command.scalar > 0.0))
                    return EditStatus::Fail("线型比例必须为正（当前值 " +
                                            edit::FormatNumber(command.scalar) + "）");
                properties_.SetLinetypeScale(command.scalar);
                MarkModelEdited();
                return EditStatus::Success();
            }
            return EditStatus::Fail("该实体族没有实现编辑键: " + command.key);
        case K::kSetText:

            return EditStatus::Fail("该实体族没有实现编辑键: " + command.key);

        case K::kSetLayer:
            if (command.layer_handle == 0)
                return EditStatus::Fail("图层句柄为 0（未指定图层）⇒ 拒绝换层");
            if (command.layer_handle == layer_handle_)
                return EditStatus::Success();
            layer_handle_ = command.layer_handle;
            MarkModelEdited();
            return EditStatus::Success();
        case K::kSetLinetype: {

            if (command.linetype_handle == 0) {
                properties_.SetLtypeFlags(0);
                ltype_handle_ = 0;
                MarkModelEdited();
                return EditStatus::Success();
            }
            properties_.SetLtypeFlags(3);
            ltype_handle_ = command.linetype_handle;
            MarkModelEdited();
            return EditStatus::Success();
        }
        case K::kSetLinetypeSlot: {

            const auto slot = static_cast<edit::LinetypeSlot>(command.linetype_slot);
            switch (slot) {
                case edit::LinetypeSlot::kByLayer:
                case edit::LinetypeSlot::kByBlock:
                case edit::LinetypeSlot::kContinuous:
                    properties_.SetLtypeFlags(command.linetype_slot);
                    ltype_handle_ = 0;
                    MarkModelEdited();
                    return EditStatus::Success();
                case edit::LinetypeSlot::kExplicit:
                    return EditStatus::Fail(
                        "显式线型档必须给句柄（用 SetLinetype(句柄)），本命令只收 "
                        "ByLayer/ByBlock/Continuous");
            }
            return EditStatus::Fail("线型档非法（只接受 0..2）: " +
                                    std::to_string(command.linetype_slot));
        }
        case K::kSetLineWeight: {
            const int raw = static_cast<int>(command.scalar);

            const bool physical = raw >= 0 && raw <= 23;
            const bool inherited = raw == 29 || raw == 30 || raw == 31;
            if (!physical && !inherited)
                return EditStatus::Fail("线宽原码越界（只接受 0..23 / 29 / 30 / 31）: " +
                                        std::to_string(raw));
            properties_.SetLineWeightRaw(static_cast<std::int16_t>(raw));
            MarkModelEdited();
            return EditStatus::Success();
        }
        case K::kSetInvisible:
            properties_.SetInvisible(command.invisible);
            MarkModelEdited();
            return EditStatus::Success();
    }
    return EditStatus::Fail("未知编辑命令");
}

}
