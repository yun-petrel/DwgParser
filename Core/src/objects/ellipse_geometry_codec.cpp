#include "dwg/core/objects/ellipse_geometry_codec.hpp"

namespace dwg::core::objects {

bool TryParseEllipseGeometry(io::BitReader& br, EllipseGeometry* out) {
    if (out == nullptr) return false;
    try {
        double cx = 0.0, cy = 0.0, cz = 0.0;
        br.Read3BD(cx, cy, cz);
        double mx = 0.0, my = 0.0, mz = 0.0;
        br.Read3BD(mx, my, mz);
        double nx = 0.0, ny = 0.0, nz = 1.0;
        br.Read3BD(nx, ny, nz);
        const double axis_ratio = br.ReadBD();
        const double start_angle = br.ReadBD();
        const double end_angle = br.ReadBD();
        out->center = Vec3{cx, cy, cz};
        out->major_axis = Vec3{mx, my, mz};
        out->normal = Vec3{nx, ny, nz};
        out->axis_ratio = axis_ratio;
        out->start_angle = start_angle;
        out->end_angle = end_angle;
    } catch (const io::BitStreamError&) {
        return false;
    }
    return true;
}

void WriteEllipseGeometry(io::BitWriter& w, const EllipseGeometry& g) {
    w.Write3BD(g.center.x, g.center.y, g.center.z);
    w.Write3BD(g.major_axis.x, g.major_axis.y, g.major_axis.z);
    w.Write3BD(g.normal.x, g.normal.y, g.normal.z);
    w.WriteBD(g.axis_ratio);
    w.WriteBD(g.start_angle);
    w.WriteBD(g.end_angle);
}

}
