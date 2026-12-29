#include "dwg/core/model/entities/body.hpp"
#include "dwg/core/model/entities/region.hpp"
#include "dwg/core/model/entities/solid3d.hpp"

#include "entity_reader_families.hpp"

namespace dwg::core::objects::families {

std::unique_ptr<Entity> ReadRegion(io::BitReader& br, DwgVersion version,
                                   const std::uint64_t handle,
                                   const std::int64_t handle_stream_start) {
    (void)version;

    auto region = std::make_unique<::dwg::core::Region>(handle);

    region->ReadBody(br, handle_stream_start);
    return region;
}

std::unique_ptr<Entity> ReadSolid3d(io::BitReader& br, DwgVersion version,
                                    const std::uint64_t handle,
                                    const std::int64_t handle_stream_start) {
    (void)version;

    auto solid = std::make_unique<::dwg::core::Solid3d>(handle);

    solid->ReadBody(br, handle_stream_start);
    return solid;
}

std::unique_ptr<Entity> ReadBody(io::BitReader& br, DwgVersion version,
                                 const std::uint64_t handle,
                                 const std::int64_t handle_stream_start) {
    (void)version;

    auto body = std::make_unique<::dwg::core::Body>(handle);

    body->ReadBody(br, handle_stream_start);
    return body;
}

}
