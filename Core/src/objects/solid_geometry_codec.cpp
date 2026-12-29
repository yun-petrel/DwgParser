#include "dwg/core/objects/solid_geometry_codec.hpp"

namespace dwg::core::objects {

bool TryParseSolidGeometry(io::BitReader& br, SolidGeometry* out) {
    if (out == nullptr) return false;
    try {
        out->thickness = br.ReadBT();
        out->elevation = br.ReadBD();
        for (int i = 0; i < 4; ++i) {
            double x = 0.0, y = 0.0;
            br.Read2RD(x, y);
            out->corners[i] = Vec2{x, y};
        }
        double ex = 0.0, ey = 0.0, ez = 1.0;
        br.ReadBE(ex, ey, ez);
        out->extrusion = Vec3{ex, ey, ez};
    } catch (const io::BitStreamError&) {
        return false;
    }
    return true;
}

void WriteSolidGeometry(io::BitWriter& w, const SolidGeometry& g) {
    w.WriteBT(g.thickness);
    w.WriteBD(g.elevation);
    for (const auto& c : g.corners) {
        w.WriteRD(c.x);
        w.WriteRD(c.y);
    }
    w.WriteBE(g.extrusion.x, g.extrusion.y, g.extrusion.z);
}

}
