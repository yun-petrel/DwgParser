#include "dwg/core/objects/polyline2d_geometry_codec.hpp"

namespace dwg::core::objects {
namespace {

[[nodiscard]] bool ReadsNumOwned(DwgVersion version) noexcept {
    return version != DwgVersion::kAc1015;
}

}

bool TryParsePolyline2dGeometry(io::BitReader& br, DwgVersion version,
                                Polyline2dGeometry* out) {
    if (out == nullptr) return false;
    try {
        out->flag = br.ReadBS();
        out->curve_type = br.ReadBS();
        out->start_width = br.ReadBD();
        out->end_width = br.ReadBD();
        out->thickness = br.ReadBT();
        out->elevation = br.ReadBD();
        br.ReadBE(out->extrusion.x, out->extrusion.y, out->extrusion.z);
        if (ReadsNumOwned(version)) {
            const std::int32_t num_owned = br.ReadBL();
            if (num_owned < 0 || num_owned > 100000) return false;
            out->num_owned = num_owned;
        }
    } catch (const io::BitStreamError&) {
        return false;
    }
    return true;
}

void WritePolyline2dGeometry(io::BitWriter& w, DwgVersion version,
                             const Polyline2dGeometry& g) {
    w.WriteBS(g.flag);
    w.WriteBS(g.curve_type);
    w.WriteBD(g.start_width);
    w.WriteBD(g.end_width);
    w.WriteBT(g.thickness);
    w.WriteBD(g.elevation);
    w.WriteBE(g.extrusion.x, g.extrusion.y, g.extrusion.z);
    if (ReadsNumOwned(version)) {
        w.WriteBL(static_cast<std::uint32_t>(g.num_owned));
    }
}

bool TryParseVertex2dGeometry(io::BitReader& br, Vertex2dGeometry* out) {
    if (out == nullptr) return false;
    try {
        out->flag = br.ReadRC();
        double px = 0.0, py = 0.0, pz = 0.0;
        br.Read3BD(px, py, pz);
        out->position = Vec3{px, py, pz};
        out->start_width = br.ReadBD();
        out->end_width = -1.0;
        if (out->start_width >= 0.0) out->end_width = br.ReadBD();
        out->bulge = br.ReadBD();
        out->tangent_direction = br.ReadBD();
    } catch (const io::BitStreamError&) {
        return false;
    }
    return true;
}

void WriteVertex2dGeometry(io::BitWriter& w, const Vertex2dGeometry& g) {
    w.WriteRC(g.flag);
    w.Write3BD(g.position.x, g.position.y, g.position.z);
    w.WriteBD(g.start_width);
    if (g.start_width >= 0.0) w.WriteBD(g.end_width);
    w.WriteBD(g.bulge);
    w.WriteBD(g.tangent_direction);
}

}
