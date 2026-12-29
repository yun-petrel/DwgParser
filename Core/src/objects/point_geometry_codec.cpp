#include "dwg/core/objects/point_geometry_codec.hpp"

namespace dwg::core::objects {

bool TryParsePointGeometry(io::BitReader& br, PointGeometry* out) {
    if (out == nullptr) return false;
    try {
        double x = 0.0, y = 0.0, z = 0.0;
        br.Read3BD(x, y, z);
        const double thickness = br.ReadBT();
        double ex = 0.0, ey = 0.0, ez = 1.0;
        br.ReadBE(ex, ey, ez);
        const double x_angle = br.ReadBD();
        out->position = Vec3{x, y, z};
        out->thickness = thickness;
        out->extrusion = Vec3{ex, ey, ez};
        out->x_angle = x_angle;
    } catch (const io::BitStreamError&) {
        return false;
    }
    return true;
}

void WritePointGeometry(io::BitWriter& w, const PointGeometry& g) {
    w.Write3BD(g.position.x, g.position.y, g.position.z);
    w.WriteBT(g.thickness);
    w.WriteBE(g.extrusion.x, g.extrusion.y, g.extrusion.z);
    w.WriteBD(g.x_angle);
}

}
