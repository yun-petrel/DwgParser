#include "dwg/core/objects/circle_geometry_codec.hpp"

namespace dwg::core::objects {

bool TryParseCircleGeometry(io::BitReader& br, CircleGeometry* out) {
    if (out == nullptr) return false;
    try {
        double cx = 0.0, cy = 0.0, cz = 0.0;
        br.Read3BD(cx, cy, cz);
        const double radius = br.ReadBD();
        const double thickness = br.ReadBT();
        double ex = 0.0, ey = 0.0, ez = 1.0;
        br.ReadBE(ex, ey, ez);
        out->center = Vec3{cx, cy, cz};
        out->radius = radius;
        out->thickness = thickness;
        out->extrusion = Vec3{ex, ey, ez};
    } catch (const io::BitStreamError&) {
        return false;
    }
    return true;
}

void WriteCircleGeometry(io::BitWriter& w, const CircleGeometry& g) {
    w.Write3BD(g.center.x, g.center.y, g.center.z);
    w.WriteBD(g.radius);
    w.WriteBT(g.thickness);
    w.WriteBE(g.extrusion.x, g.extrusion.y, g.extrusion.z);
}

bool TryParseArcGeometry(io::BitReader& br, ArcGeometry* out) {
    if (out == nullptr) return false;
    try {
        double cx = 0.0, cy = 0.0, cz = 0.0;
        br.Read3BD(cx, cy, cz);
        const double radius = br.ReadBD();

        const double thickness = br.ReadBT();
        double ex = 0.0, ey = 0.0, ez = 1.0;
        br.ReadBE(ex, ey, ez);
        const double start_angle = br.ReadBD();
        const double end_angle = br.ReadBD();
        out->center = Vec3{cx, cy, cz};
        out->radius = radius;
        out->start_angle = start_angle;
        out->end_angle = end_angle;
        out->thickness = thickness;
        out->extrusion = Vec3{ex, ey, ez};
    } catch (const io::BitStreamError&) {
        return false;
    }
    return true;
}

void WriteArcGeometry(io::BitWriter& w, const ArcGeometry& g) {
    w.Write3BD(g.center.x, g.center.y, g.center.z);
    w.WriteBD(g.radius);
    w.WriteBT(g.thickness);
    w.WriteBE(g.extrusion.x, g.extrusion.y, g.extrusion.z);
    w.WriteBD(g.start_angle);
    w.WriteBD(g.end_angle);
}

}
