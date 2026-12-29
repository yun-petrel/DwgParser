#include "dwg/core/objects/entity_factory.hpp"

#include <mutex>

#include "dwg/core/model/entities/arc.hpp"
#include "dwg/core/model/entities/block_markers.hpp"
#include "dwg/core/model/entities/circle.hpp"
#include "dwg/core/model/entities/ellipse.hpp"
#include "dwg/core/model/entities/infinite_line.hpp"
#include "dwg/core/model/entities/insert.hpp"
#include "dwg/core/model/entities/dimension.hpp"
#include "dwg/core/model/entities/tolerance.hpp"
#include "dwg/core/model/entities/hatch.hpp"
#include "dwg/core/model/entities/mleader.hpp"
#include "dwg/core/model/entities/table.hpp"
#include "dwg/core/model/entities/leader.hpp"
#include "dwg/core/model/entities/lw_polyline.hpp"
#include "dwg/core/model/entities/line.hpp"
#include "dwg/core/model/entities/mtext.hpp"
#include "dwg/core/model/entities/point.hpp"
#include "dwg/core/model/entities/polyline_2d.hpp"
#include "dwg/core/model/entities/polyline_3d.hpp"
#include "dwg/core/model/entities/region.hpp"
#include "dwg/core/model/entities/shape.hpp"
#include "dwg/core/model/entities/solid3d.hpp"
#include "dwg/core/model/entities/body.hpp"
#include "dwg/core/model/entities/mline.hpp"
#include "dwg/core/model/entities/wipeout.hpp"
#include "dwg/core/model/entities/solid.hpp"
#include "dwg/core/model/entities/spline.hpp"
#include "dwg/core/model/entities/face_3d.hpp"
#include "dwg/core/model/entities/text.hpp"
#include "dwg/core/model/entities/viewport.hpp"

namespace dwg::core::objects {
namespace {

void RegisterInto(EntityFactory& factory) {
    factory.Register(EntityType::kLine, "Line",
                     [](EntityHandle h) { return std::make_unique<Line>(h); });
    factory.Register(EntityType::kCircle, "Circle",
                     [](EntityHandle h) { return std::make_unique<Circle>(h); });
    factory.Register(EntityType::kArc, "Arc",
                     [](EntityHandle h) { return std::make_unique<Arc>(h); });
    factory.Register(EntityType::kPoint, "Point",
                     [](EntityHandle h) { return std::make_unique<Point>(h); });
    factory.Register(EntityType::kText, "Text",
                     [](EntityHandle h) { return std::make_unique<Text>(h); });
    factory.Register(EntityType::kAttDef, "AttDef",
                     [](EntityHandle h) { return std::make_unique<AttDef>(h); });
    factory.Register(EntityType::kAttrib, "Attrib",
                     [](EntityHandle h) { return std::make_unique<Attrib>(h); });
    factory.Register(EntityType::kMText, "MText",
                     [](EntityHandle h) { return std::make_unique<MText>(h); });
    factory.Register(EntityType::kLwPolyline, "LwPolyline",
                     [](EntityHandle h) { return std::make_unique<LwPolyline>(h); });
    factory.Register(EntityType::kPolyline2d, "Polyline2D",
                     [](EntityHandle h) { return std::make_unique<Polyline2d>(h); });
    factory.Register(EntityType::kVertex2d, "Vertex2D",
                     [](EntityHandle h) { return std::make_unique<Vertex2d>(h); });
    factory.Register(EntityType::kPolyline3d, "Polyline3D",
                     [](EntityHandle h) { return std::make_unique<Polyline3d>(h); });
    factory.Register(EntityType::kVertex3d, "Vertex3D",
                     [](EntityHandle h) { return std::make_unique<Vertex3d>(h); });
    factory.Register(EntityType::kInsert, "Insert",
                     [](EntityHandle h) { return std::make_unique<Insert>(h); });
    factory.Register(EntityType::kEllipse, "Ellipse",
                     [](EntityHandle h) { return std::make_unique<Ellipse>(h); });
    factory.Register(EntityType::kSpline, "Spline",
                     [](EntityHandle h) { return std::make_unique<Spline>(h); });
    factory.Register(EntityType::kShape, "Shape",
                     [](EntityHandle h) { return std::make_unique<Shape>(h); });
    factory.Register(EntityType::kSolid, "Solid",
                     [](EntityHandle h) { return std::make_unique<Solid>(h); });
    factory.Register(EntityType::kTrace, "Trace",
                     [](EntityHandle h) { return std::make_unique<Trace>(h); });
    factory.Register(EntityType::kFace3d, "3dFace",
                     [](EntityHandle h) { return std::make_unique<Face3d>(h); });
    factory.Register(EntityType::kRay, "Ray",
                     [](EntityHandle h) { return std::make_unique<Ray>(h); });
    factory.Register(EntityType::kXLine, "XLine",
                     [](EntityHandle h) { return std::make_unique<XLine>(h); });

    factory.Register(EntityType::kDimension, "Dimension",
                     [](EntityHandle h) { return std::make_unique<DimensionLinear>(h); });
    factory.Register(EntityType::kTolerance, "Tolerance",
                     [](EntityHandle h) { return std::make_unique<Tolerance>(h); });
    factory.Register(EntityType::kHatch, "Hatch",
                     [](EntityHandle h) { return std::make_unique<Hatch>(h); });
    factory.Register(EntityType::kMLeader, "MLeader",
                     [](EntityHandle h) { return std::make_unique<MLeader>(h); });
    factory.Register(EntityType::kTable, "Table",
                     [](EntityHandle h) { return std::make_unique<Table>(h); });

    factory.Register(EntityType::kLeader, "Leader",
                     [](EntityHandle h) { return std::make_unique<Leader>(h); });
    factory.Register(EntityType::kViewport, "Viewport",
                     [](EntityHandle h) { return std::make_unique<Viewport>(h); });
    factory.Register(EntityType::kRegion, "Region",
                     [](EntityHandle h) { return std::make_unique<Region>(h); });
    factory.Register(EntityType::kSolid3d, "Solid3d",
                     [](EntityHandle h) { return std::make_unique<Solid3d>(h); });
    factory.Register(EntityType::kBody, "Body",
                     [](EntityHandle h) { return std::make_unique<Body>(h); });
    factory.Register(EntityType::kMLine, "Mline",
                     [](EntityHandle h) { return std::make_unique<MLine>(h); });
    factory.Register(EntityType::kWipeout, "Wipeout",
                     [](EntityHandle h) { return std::make_unique<Wipeout>(h); });
    factory.Register(EntityType::kBlock, "Block",
                     [](EntityHandle h) { return std::make_unique<BlockMarker>(h); });
    factory.Register(EntityType::kEndBlk, "EndBlk",
                     [](EntityHandle h) { return std::make_unique<EndBlk>(h); });
    factory.Register(EntityType::kSeqEnd, "SeqEnd",
                     [](EntityHandle h) { return std::make_unique<SeqEnd>(h); });
}

}

void EnsureBuiltinEntitiesRegistered(EntityFactory& factory) {
    static std::once_flag flag;
    std::call_once(flag, [&factory] { RegisterInto(factory); });
}

}
