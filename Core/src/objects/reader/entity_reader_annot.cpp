#include "dwg/core/objects/reader/entity_reader.hpp"

#include <vector>

#include "entity_reader_families.hpp"
#include "dwg/core/model/entities/leader.hpp"
#include "dwg/core/model/entities/viewport.hpp"

namespace dwg::core::objects::families {

std::unique_ptr<Entity> ReadLeader(io::BitReader& br, DwgVersion version, std::uint64_t handle) {
    auto l = std::make_unique<Leader>(handle);
    l->SetUnknownBit1(br.ReadB());
    l->SetAnnotType(br.ReadBS());
    l->SetPathType(br.ReadBS());
    const std::int32_t num_points = static_cast<std::int32_t>(br.ReadBL());
    if (num_points < 0 || num_points > 10000) return nullptr;
    std::vector<Vec3> points;
    points.reserve(static_cast<std::size_t>(num_points));
    for (std::int32_t i = 0; i < num_points; ++i) {
        double px = 0.0, py = 0.0, pz = 0.0;
        br.Read3BD(px, py, pz);
        points.push_back(Vec3{px, py, pz});
    }
    l->SetPoints(std::move(points));
    double ox = 0.0, oy = 0.0, oz = 0.0;
    br.Read3BD(ox, oy, oz);
    l->SetOrigin(Vec3{ox, oy, oz});
    br.Read3BD(ox, oy, oz);
    l->SetExtrusion(Vec3{ox, oy, oz});
    br.Read3BD(ox, oy, oz);
    l->SetXDirection(Vec3{ox, oy, oz});
    br.Read3BD(ox, oy, oz);
    l->SetInsertionOffset(Vec3{ox, oy, oz});

    const bool is_r2000_to_2007 = version == DwgVersion::kAc1015 || version == DwgVersion::kAc1018 ||
                                  version == DwgVersion::kAc1021;
    const bool is_r2010_plus = version == DwgVersion::kAc1024 || version == DwgVersion::kAc1027 ||
                               version == DwgVersion::kAc1032;
    if (!is_r2000_to_2007 && !is_r2010_plus) return l;

    double ex = 0.0, ey = 0.0, ez = 0.0;
    br.Read3BD(ex, ey, ez);
    l->SetEndPointProjection(Vec3{ex, ey, ez});
    if (is_r2000_to_2007) {
        l->SetBoxHeight(br.ReadBD());
        l->SetBoxWidth(br.ReadBD());
    }
    l->SetHooklineDir(br.ReadB());
    l->SetArrowheadOn(br.ReadB());
    l->SetArrowheadType(br.ReadBS());
    l->SetTailUnknownBit4(br.ReadB());
    l->SetTailUnknownBit5(br.ReadB());
    return l;
}

std::unique_ptr<Entity> ReadViewport(io::BitReader& br, DwgVersion version, std::uint64_t handle) {
    auto v = std::make_unique<Viewport>(handle);

    const bool has_grid_major = version == DwgVersion::kAc1021 || version == DwgVersion::kAc1024 ||
                                version == DwgVersion::kAc1027 || version == DwgVersion::kAc1032;
    const bool has_shade_plot = version != DwgVersion::kAc1015;
    const bool has_lighting = has_grid_major;

    double cx = 0.0, cy = 0.0, cz = 0.0;
    br.Read3BD(cx, cy, cz);
    v->SetCenter(Vec2{cx, cy});
    v->SetElevation(cz);
    v->SetWidth(br.ReadBD());
    v->SetHeight(br.ReadBD());

    br.Read3BD(cx, cy, cz);
    v->SetViewTarget(Vec2{cx, cy});
    v->SetViewTargetZ(cz);
    br.Read3BD(cx, cy, cz);
    v->SetViewDirection(Vec2{cx, cy});
    v->SetViewDirectionZ(cz);
    v->SetTwist(br.ReadBD());
    v->SetViewSize(br.ReadBD());
    v->SetLensLength(br.ReadBD());
    v->SetFrontClipZ(br.ReadBD());
    v->SetBackClipZ(br.ReadBD());
    v->SetSnapAngle(br.ReadBD());

    double vx = 0.0, vy = 0.0;
    br.Read2RD(vx, vy);
    v->SetViewCenter(Vec2{vx, vy});
    br.Read2RD(vx, vy);
    v->SetSnapBase(Vec2{vx, vy});
    br.Read2RD(vx, vy);
    v->SetSnapUnit(Vec2{vx, vy});
    br.Read2RD(vx, vy);
    v->SetGridUnit(Vec2{vx, vy});

    v->SetCircleZoom(br.ReadBS());
    if (has_grid_major) v->SetGridMajor(br.ReadBS());
    v->SetNumFrozenLayers(br.ReadBL());
    v->SetStatusFlag(br.ReadBL());
    v->SetStyleSheet(br.ReadTV());
    v->SetRenderMode(br.ReadRC());

    v->SetUcsAtOrigin(br.ReadB());
    v->SetUcsVp(br.ReadB());
    double ux = 0.0, uy = 0.0, uz = 0.0;
    br.Read3BD(ux, uy, uz);
    v->SetUcsOrigin(Vec3{ux, uy, uz});
    br.Read3BD(ux, uy, uz);
    v->SetUcsXDir(Vec3{ux, uy, uz});
    br.Read3BD(ux, uy, uz);
    v->SetUcsYDir(Vec3{ux, uy, uz});
    v->SetUcsElevation(br.ReadBD());
    v->SetUcsOrthoView(br.ReadBS());

    if (has_shade_plot) v->SetShadePlotMode(br.ReadBS());
    if (has_lighting) {

        v->SetHasLighting(true);
        v->SetUseDefaultLights(br.ReadB());
        v->SetDefaultLightingType(br.ReadRC());
        v->SetBrightness(br.ReadBD());
        v->SetContrast(br.ReadBD());
        const std::int16_t amb_index = br.ReadBS();
        (void)br.ReadBL();
        const std::uint8_t amb_flag = static_cast<std::uint8_t>(br.ReadRC());
        if (amb_flag < 4) {

            if ((amb_flag & 1) != 0) v->SetAmbientName(br.ReadTV());
            if ((amb_flag & 2) != 0) v->SetAmbientBook(br.ReadTV());
        }
        v->SetAmbientColorIndex(amb_index);
    }
    return v;
}

}
