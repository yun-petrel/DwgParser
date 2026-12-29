#include "dwg/core/objects/leader_geometry_codec.hpp"

namespace dwg::core::objects {

namespace {

bool LeaderTailR2000To2007(DwgVersion v) {
    return v == DwgVersion::kAc1015 || v == DwgVersion::kAc1018 || v == DwgVersion::kAc1021;
}
bool LeaderTailR2010Plus(DwgVersion v) {
    return v == DwgVersion::kAc1024 || v == DwgVersion::kAc1027 || v == DwgVersion::kAc1032;
}

}

bool TryParseLeaderGeometry(io::BitReader& br, DwgVersion version, LeaderGeometry* out) {
    if (out == nullptr) return false;
    try {
        out->unknown_bit1 = br.ReadB() != 0;
        out->annot_type = br.ReadBS();
        out->path_type = br.ReadBS();
        const std::int32_t num_points = static_cast<std::int32_t>(br.ReadBL());
        if (num_points < 0 || num_points > 10000) return false;
        out->points.clear();
        out->points.reserve(static_cast<std::size_t>(num_points));
        for (std::int32_t i = 0; i < num_points; ++i) {
            double px = 0.0, py = 0.0, pz = 0.0;
            br.Read3BD(px, py, pz);
            out->points.push_back(Vec3{px, py, pz});
        }
        double x = 0.0, y = 0.0, z = 0.0;
        br.Read3BD(x, y, z); out->origin = Vec3{x, y, z};
        br.Read3BD(x, y, z); out->extrusion = Vec3{x, y, z};
        br.Read3BD(x, y, z); out->x_direction = Vec3{x, y, z};
        br.Read3BD(x, y, z); out->insertion_offset = Vec3{x, y, z};

        const bool tail = LeaderTailR2000To2007(version) || LeaderTailR2010Plus(version);
        if (tail) {
            br.Read3BD(x, y, z); out->end_point_projection = Vec3{x, y, z};
            if (LeaderTailR2000To2007(version)) {
                out->box_height = br.ReadBD();
                out->box_width = br.ReadBD();
            }
            out->hookline_dir = br.ReadB() != 0;
            out->arrowhead_on = br.ReadB() != 0;
            out->arrowhead_type = br.ReadBS();
            (void)br.ReadB();
            (void)br.ReadB();
        }
    } catch (const io::BitStreamError&) {
        return false;
    }
    return true;
}

void WriteLeaderGeometry(io::BitWriter& w, DwgVersion version, const LeaderGeometry& g) {
    w.WriteB(g.unknown_bit1 ? 1 : 0);
    w.WriteBS(g.annot_type);
    w.WriteBS(g.path_type);
    w.WriteBL(static_cast<std::int32_t>(g.points.size()));
    for (const auto& p : g.points) w.Write3BD(p.x, p.y, p.z);
    w.Write3BD(g.origin.x, g.origin.y, g.origin.z);
    w.Write3BD(g.extrusion.x, g.extrusion.y, g.extrusion.z);
    w.Write3BD(g.x_direction.x, g.x_direction.y, g.x_direction.z);
    w.Write3BD(g.insertion_offset.x, g.insertion_offset.y, g.insertion_offset.z);

    const bool tail = LeaderTailR2000To2007(version) || LeaderTailR2010Plus(version);
    if (tail) {
        w.Write3BD(g.end_point_projection.x, g.end_point_projection.y, g.end_point_projection.z);
        if (LeaderTailR2000To2007(version)) {
            w.WriteBD(g.box_height);
            w.WriteBD(g.box_width);
        }
        w.WriteB(g.hookline_dir ? 1 : 0);
        w.WriteB(g.arrowhead_on ? 1 : 0);
        w.WriteBS(g.arrowhead_type);
        w.WriteB(0);
        w.WriteB(0);
    }
}

}
