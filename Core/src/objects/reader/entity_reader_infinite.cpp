#include "dwg/core/objects/reader/entity_reader.hpp"

#include "entity_reader_families.hpp"
#include "dwg/core/model/entities/infinite_line.hpp"

namespace dwg::core::objects::families {

namespace {

template <typename T>
std::unique_ptr<Entity> ReadInfiniteLine(io::BitReader& br, std::uint64_t handle) {
    auto line = std::make_unique<T>(handle);
    double px = 0.0, py = 0.0, pz = 0.0;
    br.Read3BD(px, py, pz);
    double dx = 1.0, dy = 0.0, dz = 0.0;
    br.Read3BD(dx, dy, dz);
    line->SetPoint(Vec3{px, py, pz});
    line->SetDirection(Vec3{dx, dy, dz});
    return line;
}

}

std::unique_ptr<Entity> ReadRay(io::BitReader& br, DwgVersion , std::uint64_t handle) {
    return ReadInfiniteLine<Ray>(br, handle);
}

std::unique_ptr<Entity> ReadXLine(io::BitReader& br, DwgVersion ,
                                  std::uint64_t handle) {
    return ReadInfiniteLine<XLine>(br, handle);
}

}
