#include "dwg/core/objects/reader/entity_reader.hpp"

#include "entity_reader_families.hpp"
#include "dwg/core/model/entities/shape.hpp"

namespace dwg::core::objects::families {

std::unique_ptr<Entity> ReadShape(io::BitReader& br, DwgVersion ,
                                  std::uint64_t handle) {
    auto shape = std::make_unique<Shape>(handle);

    double ix = 0.0, iy = 0.0, iz = 0.0;
    br.Read3BD(ix, iy, iz);
    const double size = br.ReadBD();
    const double rotation = br.ReadBD();
    const double width_factor = br.ReadBD();
    const double oblique = br.ReadBD();
    const double thickness = br.ReadBD();
    const std::int16_t shape_id = br.ReadBS();
    double ex = 0.0, ey = 0.0, ez = 1.0;
    br.ReadBE(ex, ey, ez);

    shape->SetInsertion(Vec3{ix, iy, iz});
    shape->SetSize(size);
    shape->SetRotation(rotation);
    shape->SetWidthFactor(width_factor);
    shape->SetObliqueAngle(oblique);
    shape->SetThickness(thickness);
    shape->SetShapeId(shape_id);
    shape->SetExtrusion(Vec3{ex, ey, ez});
    shape->ClearModelEdited();
    return shape;
}

}
