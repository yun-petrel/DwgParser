#include "dwg/core/objects/reader/entity_reader.hpp"

#include <array>

#include "entity_reader_families.hpp"
#include "dwg/core/model/entities/face_3d.hpp"
#include "dwg/core/model/entities/mesh.hpp"
#include "dwg/core/model/entities/solid.hpp"

#include <cstdio>

namespace dwg::core::objects::families {

namespace {

void ReadSolidBody(io::BitReader& br, SolidBase& s) {
    s.SetThickness(br.ReadBT());
    s.SetElevation(br.ReadBD());
    std::array<Vec2, 4> corners{};
    for (int i = 0; i < 4; ++i) {
        double x = 0.0, y = 0.0;
        br.Read2RD(x, y);
        corners[static_cast<std::size_t>(i)] = Vec2{x, y};
    }
    double ex = 0.0, ey = 0.0, ez = 1.0;
    br.ReadBE(ex, ey, ez);
    s.SetCorners(corners);
    s.SetExtrusion(Vec3{ex, ey, ez});
}

}

std::unique_ptr<Entity> ReadSolid(io::BitReader& br, DwgVersion ,
                                  std::uint64_t handle) {
    auto s = std::make_unique<Solid>(handle);
    ReadSolidBody(br, *s);
    return s;
}

std::unique_ptr<Entity> ReadTrace(io::BitReader& br, DwgVersion ,
                                  std::uint64_t handle) {
    auto s = std::make_unique<Trace>(handle);
    ReadSolidBody(br, *s);
    return s;
}

std::unique_ptr<Entity> ReadFace3d(io::BitReader& br, DwgVersion ,
                                   std::uint64_t handle) {
    auto f = std::make_unique<Face3d>(handle);
    const bool has_no_flags = br.ReadB();
    const bool z_is_zero = br.ReadB();
    f->SetInvisFlagsAbsent(has_no_flags);
    f->SetCornerZIsZero(z_is_zero);
    std::array<Vec3, 4> corners{};

    double x1 = br.ReadRD();
    double y1 = br.ReadRD();
    double z1 = 0.0;
    if (!z_is_zero) z1 = br.ReadRD();
    corners[0] = Vec3{x1, y1, z1};

    for (int i = 1; i < 4; ++i) {
        const Vec3& prev = corners[static_cast<std::size_t>(i - 1)];
        corners[static_cast<std::size_t>(i)] =
            Vec3{br.ReadDD(prev.x), br.ReadDD(prev.y), br.ReadDD(prev.z)};
    }
    if (!has_no_flags) f->SetInvisFlags(br.ReadBS());
    f->SetCorners(corners);
    return f;
}

std::unique_ptr<Entity> ReadMesh(io::BitReader& br, DwgVersion ,
                                 std::uint64_t handle) {
    auto mesh = std::make_unique<Mesh>(handle);

    constexpr std::int32_t kMaxCount = 1 << 20;
    try {
        mesh->SetDLevel(br.ReadBS());
        mesh->SetWatertight(br.ReadB());
        const std::int32_t subdiv = br.ReadBL();
        if (subdiv < 0) return mesh;
        mesh->SetSubdivisionLevel(static_cast<std::uint32_t>(subdiv));

        const std::int32_t num_vertex = br.ReadBL();
        if (num_vertex < 0 || num_vertex > kMaxCount) return mesh;
        mesh->MutableVertices().reserve(static_cast<std::size_t>(num_vertex));
        for (std::int32_t i = 0; i < num_vertex; ++i) {
            double x = 0.0, y = 0.0, z = 0.0;
            br.Read3BD(x, y, z);
            mesh->MutableVertices().push_back(Vec3{x, y, z});
        }

        const std::int32_t num_faces = br.ReadBL();
        if (num_faces < 0 || num_faces > kMaxCount) return mesh;
        mesh->MutableFaceList().reserve(static_cast<std::size_t>(num_faces));
        for (std::int32_t i = 0; i < num_faces; ++i) {
            const std::int32_t v = br.ReadBL();
            mesh->MutableFaceList().push_back(static_cast<std::uint32_t>(v));
        }

        const std::int32_t num_edges = br.ReadBL();
        if (num_edges < 0 || num_edges > kMaxCount) return mesh;
        mesh->MutableEdges().reserve(static_cast<std::size_t>(num_edges));
        for (std::int32_t i = 0; i < num_edges; ++i) {
            const std::int32_t from = br.ReadBL();
            const std::int32_t to = br.ReadBL();
            mesh->MutableEdges().push_back(MeshEdge{static_cast<std::uint32_t>(from),
                                                    static_cast<std::uint32_t>(to)});
        }

        const std::int32_t num_crease = br.ReadBL();
        if (num_crease < 0 || num_crease > kMaxCount) return mesh;
        mesh->MutableCreases().reserve(static_cast<std::size_t>(num_crease));
        for (std::int32_t i = 0; i < num_crease; ++i)
            mesh->MutableCreases().push_back(br.ReadBD());

        const std::int32_t num_overrides = br.ReadBL();
        if (num_overrides >= 0)
            mesh->SetSubentOverrideCount(static_cast<std::uint32_t>(num_overrides));
    } catch (const io::BitStreamError&) {

    }
    return mesh;
}

}
