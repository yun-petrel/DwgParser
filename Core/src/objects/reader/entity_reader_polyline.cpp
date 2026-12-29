#include "dwg/core/objects/reader/entity_reader.hpp"

#include <limits>
#include <vector>

#include "entity_reader_families.hpp"
#include "dwg/core/model/entities/lw_polyline.hpp"
#include "dwg/core/model/entities/polyline_2d.hpp"
#include "dwg/core/model/entities/polyline_3d.hpp"

namespace dwg::core::objects::families {

std::unique_ptr<Entity> ReadLwPolyline(io::BitReader& br, DwgVersion version,
                                       std::uint64_t handle) {
    auto pl = std::make_unique<LwPolyline>(handle);
    const std::int16_t flag = br.ReadBS();

    const bool reads_vertex_ids = static_cast<std::uint16_t>(version) >=
                                  static_cast<std::uint16_t>(DwgVersion::kAc1024);
    if ((flag & 1024) != 0 && !reads_vertex_ids) {
        return nullptr;
    }
    pl->SetClosed((flag & 512) != 0);

    pl->SetPlineGen((flag & 256) != 0);
    pl->SetRawFlag(flag);
    const bool const_width_present = (flag & 4) != 0;
    if (const_width_present) pl->SetConstantWidth(br.ReadBD());
    if ((flag & 8) != 0) pl->SetElevation(br.ReadBD());
    if ((flag & 2) != 0) pl->SetThickness(br.ReadBD());
    if ((flag & 1) != 0) {
        double ex = 0.0, ey = 0.0, ez = 1.0;
        br.Read3BD(ex, ey, ez);
        pl->SetExtrusionZ(ez);
    }
    const std::int32_t num_points = br.ReadBL();
    const std::int32_t num_bulges = (flag & 16) != 0 ? br.ReadBL() : 0;
    const std::int32_t num_vertex_ids =
        ((flag & 1024) != 0 && reads_vertex_ids) ? br.ReadBL() : 0;
    const std::int32_t num_widths = (flag & 32) != 0 ? br.ReadBL() : 0;

    if (num_points < 0 || num_points > 20000 || num_bulges < 0 || num_widths < 0 ||
        num_widths > 20000 || num_vertex_ids < 0 || num_vertex_ids > num_points) {
        return nullptr;
    }

    std::vector<Vec2> points;
    points.reserve(static_cast<std::size_t>(num_points));
    double px = 0.0, py = 0.0;
    for (std::int32_t i = 0; i < num_points; ++i) {
        double x, y;
        if (i == 0) {
            br.Read2RD(x, y);
        } else {
            x = br.ReadDD(px);
            y = br.ReadDD(py);
        }
        points.push_back(Vec2{x, y});
        px = x;
        py = y;
    }
    std::vector<double> bulges;
    for (std::int32_t i = 0; i < num_bulges && i < num_points; ++i) bulges.push_back(br.ReadBD());
    std::vector<std::int32_t> vertex_ids;
    for (std::int32_t i = 0; i < num_vertex_ids; ++i) vertex_ids.push_back(br.ReadBL());
    std::vector<double> start_widths, end_widths;
    bool uniform_width = true;
    double constant_width = 0.0;
    for (std::int32_t i = 0; i < num_widths; ++i) {
        const double sw = br.ReadBD();
        const double ew = br.ReadBD();
        start_widths.push_back(sw);
        end_widths.push_back(ew);
        if (i == 0 && !const_width_present) {
            constant_width = sw;
            if (ew != sw) uniform_width = false;
        } else if (sw != constant_width || ew != constant_width) {
            uniform_width = false;
        }
    }

    double final_width = const_width_present ? pl->ConstantWidth() : 0.0;
    if (!const_width_present) {
        if (num_widths > 0 && uniform_width) final_width = constant_width;
    }
    pl->SetPoints(std::move(points));
    pl->SetBulges(std::move(bulges));
    pl->SetVertexIds(std::move(vertex_ids));
    pl->SetVertexStartWidths(std::move(start_widths));
    pl->SetVertexEndWidths(std::move(end_widths));
    pl->SetConstantWidth(final_width);
    return pl;
}

std::unique_ptr<Entity> ReadPolyline2d(io::BitReader& br, DwgVersion version,
                                       std::uint64_t handle) {
    auto pl = std::make_unique<Polyline2d>(handle);
    const std::int16_t flag = br.ReadBS();
    pl->SetRawFlag(flag);
    pl->SetClosed((flag & 1) != 0);
    pl->SetPlineGen((flag & 2) != 0);
    pl->SetCurveType(br.ReadBS());
    pl->SetStartWidth(br.ReadBD());
    pl->SetEndWidth(br.ReadBD());
    pl->SetThickness(br.ReadBT());
    pl->SetElevation(br.ReadBD());
    double ex = 0.0, ey = 0.0, ez = 1.0;
    br.ReadBE(ex, ey, ez);
    pl->SetExtrusionZ(ez);
    if (version != DwgVersion::kAc1015) {
        const std::int32_t num_owned = br.ReadBL();
        if (num_owned < 0 || num_owned > 100000) return nullptr;
        pl->SetNumOwned(num_owned);
    }
    return pl;
}

std::unique_ptr<Entity> ReadVertex2d(io::BitReader& br, DwgVersion ,
                                     std::uint64_t handle) {
    auto v = std::make_unique<Vertex2d>(handle);
    v->SetFlag(br.ReadRC());
    double px = 0.0, py = 0.0, pz = 0.0;
    br.Read3BD(px, py, pz);
    v->SetPosition(Vec3{px, py, pz});
    const double start_width = br.ReadBD();
    double end_width = -1.0;
    if (start_width >= 0.0) end_width = br.ReadBD();
    v->SetStartWidth(start_width);
    v->SetEndWidth(end_width);
    v->SetBulge(br.ReadBD());
    v->SetTangentDirection(br.ReadBD());
    return v;
}

std::unique_ptr<Entity> ReadPolyline3d(io::BitReader& br, DwgVersion ,
                                       std::uint64_t handle) {
    auto pl = std::make_unique<Polyline3d>(handle);
    pl->SetCurveType(br.ReadRC());
    pl->SetFlag(br.ReadRC());
    return pl;
}

std::unique_ptr<Entity> ReadVertex3d(io::BitReader& br, DwgVersion ,
                                     std::uint64_t handle) {
    auto v = std::make_unique<Vertex3d>(handle);
    v->SetFlag(br.ReadRC());
    double x = 0.0, y = 0.0, z = 0.0;
    br.Read3BD(x, y, z);
    v->SetPosition(Vec3{x, y, z});
    return v;
}

}
