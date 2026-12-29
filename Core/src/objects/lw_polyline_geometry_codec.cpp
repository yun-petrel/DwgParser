#include "dwg/core/objects/lw_polyline_geometry_codec.hpp"

namespace dwg::core::objects {
namespace {

[[nodiscard]] bool ReadsVertexIds(DwgVersion version) noexcept {
    return static_cast<std::uint16_t>(version) >=
           static_cast<std::uint16_t>(DwgVersion::kAc1024);
}

}

bool TryParseLwPolylineGeometry(io::BitReader& br, DwgVersion version,
                                LwPolylineGeometry* out) {
    if (out == nullptr) return false;
    try {
        const std::int16_t flag = br.ReadBS();
        const bool r2010b_plus = ReadsVertexIds(version);
        if ((flag & 1024) != 0 && !r2010b_plus) return false;
        out->flag = flag;
        if ((flag & 4) != 0) out->constant_width = br.ReadBD();
        if ((flag & 8) != 0) out->elevation = br.ReadBD();
        if ((flag & 2) != 0) out->thickness = br.ReadBD();
        if ((flag & 1) != 0) br.Read3BD(out->extrusion.x, out->extrusion.y, out->extrusion.z);

        const std::int32_t num_points = br.ReadBL();
        const std::int32_t num_bulges = (flag & 16) != 0 ? br.ReadBL() : 0;
        const std::int32_t num_vertex_ids =
            ((flag & 1024) != 0 && r2010b_plus) ? br.ReadBL() : 0;
        const std::int32_t num_widths = (flag & 32) != 0 ? br.ReadBL() : 0;

        if (num_points < 0 || num_points > 20000 || num_bulges < 0 || num_widths < 0 ||
            num_widths > 20000 || num_vertex_ids < 0 || num_vertex_ids > num_points) {
            return false;
        }

        out->points.reserve(static_cast<std::size_t>(num_points));
        double px = 0.0, py = 0.0;
        for (std::int32_t i = 0; i < num_points; ++i) {
            double x, y;
            if (i == 0) {
                br.Read2RD(x, y);
            } else {
                x = br.ReadDD(px);
                y = br.ReadDD(py);
            }
            out->points.push_back(Vec2{x, y});
            px = x;
            py = y;
        }

        out->bulges.reserve(static_cast<std::size_t>(num_bulges));
        for (std::int32_t i = 0; i < num_bulges; ++i) out->bulges.push_back(br.ReadBD());
        out->vertex_ids.reserve(static_cast<std::size_t>(num_vertex_ids));
        for (std::int32_t i = 0; i < num_vertex_ids; ++i) {
            out->vertex_ids.push_back(br.ReadBL());
        }
        out->start_widths.reserve(static_cast<std::size_t>(num_widths));
        out->end_widths.reserve(static_cast<std::size_t>(num_widths));
        for (std::int32_t i = 0; i < num_widths; ++i) {
            out->start_widths.push_back(br.ReadBD());
            out->end_widths.push_back(br.ReadBD());
        }
    } catch (const io::BitStreamError&) {
        return false;
    }
    return true;
}

void WriteLwPolylineGeometry(io::BitWriter& w, DwgVersion version,
                             const LwPolylineGeometry& g) {
    const bool r2010b_plus = ReadsVertexIds(version);
    w.WriteBS(g.flag);
    if ((g.flag & 4) != 0) w.WriteBD(g.constant_width);
    if ((g.flag & 8) != 0) w.WriteBD(g.elevation);
    if ((g.flag & 2) != 0) w.WriteBD(g.thickness);
    if ((g.flag & 1) != 0) w.Write3BD(g.extrusion.x, g.extrusion.y, g.extrusion.z);

    w.WriteBL(static_cast<std::uint32_t>(g.points.size()));
    if ((g.flag & 16) != 0) w.WriteBL(static_cast<std::uint32_t>(g.bulges.size()));
    if ((g.flag & 1024) != 0 && r2010b_plus) {
        w.WriteBL(static_cast<std::uint32_t>(g.vertex_ids.size()));
    }
    if ((g.flag & 32) != 0) w.WriteBL(static_cast<std::uint32_t>(g.start_widths.size()));

    for (std::size_t i = 0; i < g.points.size(); ++i) {
        if (i == 0) {
            w.WriteRD(g.points[i].x);
            w.WriteRD(g.points[i].y);
        } else {
            w.WriteDD(g.points[i].x, g.points[i - 1].x);
            w.WriteDD(g.points[i].y, g.points[i - 1].y);
        }
    }
    for (const double b : g.bulges) w.WriteBD(b);
    for (const std::int32_t id : g.vertex_ids) w.WriteBL(static_cast<std::uint32_t>(id));
    for (std::size_t i = 0; i < g.start_widths.size(); ++i) {
        w.WriteBD(g.start_widths[i]);
        w.WriteBD(g.end_widths[i]);
    }
}

}
