#include <cmath>

#include "dwg/core/model/entities/mline.hpp"
#include "dwg/core/objects/reader/entity_reader.hpp"
#include "entity_reader_families.hpp"

namespace dwg::core::objects::families {
namespace {

bool AllFinite(std::initializer_list<double> xs) noexcept {
    for (const double x : xs) {
        if (!std::isfinite(x)) return false;
    }
    return true;
}

}

std::unique_ptr<Entity> ReadMLine(io::BitReader& br, DwgVersion ,
                                  std::uint64_t handle) {
    const double scale = br.ReadBD();
    const std::int16_t justification = br.ReadRC();
    double bx = 0.0, by = 0.0, bz = 0.0;
    br.Read3BD(bx, by, bz);
    double ex = 0.0, ey = 0.0, ez = 1.0;
    br.Read3BD(ex, ey, ez);
    const std::int16_t flags = br.ReadBS();
    const std::int16_t num_lines = br.ReadRC();
    const std::int16_t num_verts = br.ReadBS();

    if (!AllFinite({scale, bx, by, bz, ex, ey, ez})) return nullptr;
    if (num_lines < 1 || num_lines > 64 || num_verts < 0 || num_verts > 20000) return nullptr;

    std::vector<MLineVertex> vertices;
    vertices.reserve(static_cast<std::size_t>(num_verts));
    for (std::int16_t vi = 0; vi < num_verts; ++vi) {
        double px = 0.0, py = 0.0, pz = 0.0;
        br.Read3BD(px, py, pz);
        double dx = 0.0, dy = 0.0, dz = 0.0;
        br.Read3BD(dx, dy, dz);
        double mx = 0.0, my = 0.0, mz = 0.0;
        br.Read3BD(mx, my, mz);
        if (!AllFinite({px, py, pz, dx, dy, dz, mx, my, mz})) return nullptr;

        MLineVertex vertex;
        vertex.position = Vec3{px, py, pz};
        vertex.direction = Vec3{dx, dy, dz};
        vertex.miter = Vec3{mx, my, mz};
        vertex.lines.reserve(static_cast<std::size_t>(num_lines));
        for (std::int16_t li = 0; li < num_lines; ++li) {
            const std::int16_t num_seg = br.ReadBS();
            if (num_seg < 0 || num_seg > 20000) return nullptr;
            MLineLine line;
            line.segment_params.reserve(static_cast<std::size_t>(num_seg));
            for (std::int16_t i = 0; i < num_seg; ++i) {
                const double v = br.ReadBD();
                if (!std::isfinite(v)) return nullptr;
                line.segment_params.push_back(v);
            }
            const std::int16_t num_area = br.ReadBS();
            if (num_area < 0 || num_area > 20000) return nullptr;
            line.area_fill_params.reserve(static_cast<std::size_t>(num_area));
            for (std::int16_t i = 0; i < num_area; ++i) {
                const double v = br.ReadBD();
                if (!std::isfinite(v)) return nullptr;
                line.area_fill_params.push_back(v);
            }
            vertex.lines.push_back(std::move(line));
        }
        vertices.push_back(std::move(vertex));
    }

    auto mline = std::make_unique<MLine>(handle);
    mline->SetScale(scale);
    mline->SetJustification(justification);
    mline->SetFlags(flags);
    mline->SetLineCount(num_lines);
    mline->SetBasePoint(Vec2{bx, by});
    mline->SetElevation(bz);
    mline->SetExtrusion(Vec3{ex, ey, ez});
    mline->MutableVertices() = std::move(vertices);
    return mline;
}

}
