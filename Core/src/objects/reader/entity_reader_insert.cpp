#include "dwg/core/objects/reader/entity_reader.hpp"

#include "entity_reader_families.hpp"
#include "dwg/core/model/entities/insert.hpp"

#include <cstdio>

namespace dwg::core::objects::families {

std::unique_ptr<Entity> ReadInsert(io::BitReader& br, DwgVersion version, std::uint64_t handle,
                                   bool is_minsert) {
    auto ins = std::make_unique<Insert>(handle);
    ins->SetIsMInsert(is_minsert);

    double px = 0.0, py = 0.0, pz = 0.0;
    br.Read3BD(px, py, pz);
    ins->SetPosition(Vec3{px, py, pz});

    const std::uint8_t scale_flag = br.ReadBB();
    ins->SetScaleFlagSource(scale_flag);
    double sx = 1.0, sy = 1.0, sz = 1.0;
    switch (scale_flag) {
        case 0:
            sx = br.ReadRD();
            sy = br.ReadDD(sx);
            sz = br.ReadDD(sx);
            break;
        case 1:
            sy = br.ReadDD(1.0);
            sz = br.ReadDD(1.0);
            break;
        case 2:
            sx = br.ReadRD();
            sy = sx;
            sz = sx;
            break;
        case 3:
            break;
        default: return nullptr;
    }
    ins->SetScale(sx, sy, sz);

    ins->SetRotation(br.ReadBD());

    double ex = 0.0, ey = 0.0, ez = 1.0;
    br.Read3BD(ex, ey, ez);
    ins->SetExtrusion(Vec3{ex, ey, ez});

    const bool has_attribs = br.ReadB();
    ins->SetHasAttributes(has_attribs);
    if (has_attribs && version != DwgVersion::kAc1015) {
        const std::int32_t num_owned = br.ReadBL();
        ins->SetNumOwned(num_owned);
    }
    if (is_minsert) {
        ins->SetNumColumns(br.ReadBS());
        ins->SetNumRows(br.ReadBS());
        ins->SetColumnSpacing(br.ReadBD());
        ins->SetRowSpacing(br.ReadBD());
    }
    return ins;
}

}
