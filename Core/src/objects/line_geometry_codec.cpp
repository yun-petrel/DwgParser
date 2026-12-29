#include "dwg/core/objects/line_geometry_codec.hpp"

namespace dwg::core::objects {

bool TryParseLineGeometry(io::BitReader& br, LineGeometry* out) {
    if (out == nullptr) return false;
    try {
        const bool z_is_zero = br.ReadB();
        const double sx = br.ReadRD();
        const double ex = br.ReadDD(sx);
        const double sy = br.ReadRD();
        const double ey = br.ReadDD(sy);
        double sz = 0.0;
        double ez = 0.0;
        if (!z_is_zero) {
            sz = br.ReadRD();
            ez = br.ReadDD(sz);
        }
        const double thickness = br.ReadBT();
        double ex_x = 0.0;
        double ex_y = 0.0;
        double ex_z = 1.0;
        br.ReadBE(ex_x, ex_y, ex_z);
        out->start = Vec3{sx, sy, sz};
        out->end = Vec3{ex, ey, ez};
        out->thickness = thickness;
        out->extrusion = Vec3{ex_x, ex_y, ex_z};
    } catch (const io::BitStreamError&) {
        return false;
    }
    return true;
}

void WriteLineGeometry(io::BitWriter& w, const LineGeometry& g) {
    const bool z_is_zero = g.start.z == 0.0 && g.end.z == 0.0;
    w.WriteB(z_is_zero);
    w.WriteRD(g.start.x);
    w.WriteDD(g.end.x, g.start.x);
    w.WriteRD(g.start.y);
    w.WriteDD(g.end.y, g.start.y);
    if (!z_is_zero) {
        w.WriteRD(g.start.z);
        w.WriteDD(g.end.z, g.start.z);
    }
    w.WriteBT(g.thickness);
    w.WriteBE(g.extrusion.x, g.extrusion.y, g.extrusion.z);
}

}
