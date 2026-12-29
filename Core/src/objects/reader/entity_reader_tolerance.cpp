#include "dwg/core/objects/reader/entity_reader.hpp"

#include <cmath>

#include "entity_reader_families.hpp"
#include "dwg/core/model/entities/tolerance.hpp"

namespace dwg::core::objects::families {

std::unique_ptr<Entity> ReadTolerance(io::BitReader& br, DwgVersion ,
                                      std::uint64_t handle) {
    auto tol = std::make_unique<Tolerance>(handle);

    double ix = 0.0, iy = 0.0, iz = 0.0;
    br.Read3BD(ix, iy, iz);
    double dx = 0.0, dy = 0.0, dz = 0.0;
    br.Read3BD(dx, dy, dz);
    double nx = 0.0, ny = 0.0, nz = 1.0;
    br.Read3BD(nx, ny, nz);

    if (!std::isfinite(ix) || !std::isfinite(iy) || !std::isfinite(dx) || !std::isfinite(nz))
        return nullptr;

    tol->SetInsertion(Vec2{ix, iy});
    tol->SetElevation(iz);
    tol->SetDirection(Vec3{dx, dy, dz});
    tol->SetNormal(Vec3{nx, ny, nz});
    tol->SetContent(br.ReadTV());
    return tol;
}

}
