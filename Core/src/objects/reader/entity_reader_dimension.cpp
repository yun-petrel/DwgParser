#include "dwg/core/objects/reader/entity_reader.hpp"

#include <array>

#include "entity_reader_families.hpp"
#include "dwg/core/model/entities/dimension.hpp"

#include "dwg/core/objects/edit_ops.hpp"

namespace dwg::core::objects::families {
namespace {

void ReadDimensionCommon(io::BitReader& br, DimensionBase& dim, DwgVersion version) {

    if (IsR2010Plus(version)) (void)br.ReadRC();

    double ex = 0.0, ey = 0.0, ez = 1.0;
    br.Read3BD(ex, ey, ez);
    dim.SetExtrusion(Vec3{ex, ey, ez});

    double tx = 0.0, ty = 0.0;
    br.Read2RD(tx, ty);
    dim.SetTextMid(Vec2{tx, ty});

    dim.SetElevation(br.ReadBD());
    dim.SetTextFlags(br.ReadRC());
    dim.SetUserText(br.ReadTV());

    dim.SetTextRotation(br.ReadBD());
    (void)br.ReadBD();

    double sx = 0.0, sy = 0.0, sz = 0.0;
    br.Read3BD(sx, sy, sz);
    dim.SetInsScale(Vec3{sx, sy, sz});
    (void)br.ReadBD();
    dim.SetAttachment(br.ReadBS());
    dim.SetLspaceStyle(static_cast<std::int16_t>(br.ReadBS()));
    dim.SetLspaceFactor(br.ReadBD());
    dim.SetMeasurement(br.ReadBD());

    if (version >= DwgVersion::kAc1021) {
        (void)br.ReadB();
        (void)br.ReadB();
        (void)br.ReadB();
    }

    double cx = 0.0, cy = 0.0;
    br.Read2RD(cx, cy);
    dim.SetCloneInsPt(Vec2{cx, cy});
}

void Add3BD(io::BitReader& br, DimensionBase& dim) {
    double x = 0.0, y = 0.0, z = 0.0;
    br.Read3BD(x, y, z);
    dim.AddPoint(Vec3{x, y, z});
}

}

std::unique_ptr<Entity> ReadDimension(io::BitReader& br, DwgVersion version,
                                      std::uint64_t handle, std::int16_t type_code,
                                      const std::vector<EedEntry>& eed_entries) {

    std::unique_ptr<DimensionBase> dim;
    switch (type_code) {
        case 0x14: dim = std::make_unique<DimensionOrdinate>(handle); break;
        case 0x15: dim = std::make_unique<DimensionLinear>(handle); break;
        case 0x16: dim = std::make_unique<DimensionAligned>(handle); break;
        case 0x17: dim = std::make_unique<DimensionAng3pt>(handle); break;
        case 0x18: dim = std::make_unique<DimensionAng2ln>(handle); break;
        case 0x19: dim = std::make_unique<DimensionRadius>(handle); break;
        case 0x1A: dim = std::make_unique<DimensionDiameter>(handle); break;
        default: return nullptr;
    }

    ReadDimensionCommon(br, *dim, version);

    switch (type_code) {
        case 0x15: {
            Add3BD(br, *dim);
            Add3BD(br, *dim);
            Add3BD(br, *dim);
            auto* lin = static_cast<DimensionLinear*>(dim.get());
            lin->SetObliqueAngle(br.ReadBD());
            lin->SetDimRotation(br.ReadBD());
            break;
        }
        case 0x16: {
            Add3BD(br, *dim);
            Add3BD(br, *dim);
            Add3BD(br, *dim);
            static_cast<DimensionAligned*>(dim.get())->SetObliqueAngle(br.ReadBD());
            break;
        }
        case 0x19: {
            Add3BD(br, *dim);
            Add3BD(br, *dim);
            static_cast<DimensionRadius*>(dim.get())->SetLeaderLength(br.ReadBD());
            break;
        }
        case 0x1A: {
            Add3BD(br, *dim);
            Add3BD(br, *dim);
            static_cast<DimensionDiameter*>(dim.get())->SetLeaderLength(br.ReadBD());
            break;
        }
        case 0x17: {
            Add3BD(br, *dim);
            Add3BD(br, *dim);
            Add3BD(br, *dim);
            Add3BD(br, *dim);
            break;
        }
        case 0x18: {
            double x = 0.0, y = 0.0;
            br.Read2RD(x, y);
            dim->AddPoint(Vec3{x, y, 0.0});
            Add3BD(br, *dim);
            Add3BD(br, *dim);
            Add3BD(br, *dim);
            Add3BD(br, *dim);
            break;
        }
        case 0x14: {
            Add3BD(br, *dim);
            Add3BD(br, *dim);
            Add3BD(br, *dim);
            static_cast<DimensionOrdinate*>(dim.get())->SetOrdinateAxisFlag(
                static_cast<std::int16_t>(br.ReadRC()));
            break;
        }
        default: break;
    }

    for (const auto& e : eed_entries) {
        const auto& b = e.data;

        const bool legacy_hdr =
            b.size() >= 11 && b[0] == 0 && b[1] == 7 &&
            std::equal(b.begin() + 4, b.begin() + 10, "DSTYLE");
        static constexpr std::uint8_t kUtf16Dstyle[12] = {0, 'D', 0, 'S', 0, 'T',
                                                          0, 'Y', 0, 'L', 0, 'E'};
        const bool modern_hdr =
            b.size() >= 15 && b[0] == 0 && b[1] == 6 && b[2] == 0 &&
            std::equal(b.begin() + 2, b.begin() + 14, kUtf16Dstyle);
        if (legacy_hdr || modern_hdr) {
            dim->SetDimStyleOverrides(DecodeDstyleEedPayload(b));
            dim->SetDimStyleHandleOverrides(DecodeDstyleEedHandleOverrides(b));
            break;
        }
    }
    return dim;
}

}
