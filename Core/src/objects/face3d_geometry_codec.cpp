#include "dwg/core/objects/face3d_geometry_codec.hpp"

namespace dwg::core::objects {

bool TryParseFace3dGeometry(io::BitReader& br, Face3dGeometry* out) {
    if (out == nullptr) return false;
    try {
        out->invis_flags_absent = br.ReadB();
        out->corner_z_is_zero = br.ReadB();
        const double x1 = br.ReadRD();
        const double y1 = br.ReadRD();
        double z1 = 0.0;
        if (!out->corner_z_is_zero) z1 = br.ReadRD();
        out->corners[0] = Vec3{x1, y1, z1};
        for (int i = 1; i < 4; ++i) {
            const Vec3& prev = out->corners[static_cast<std::size_t>(i - 1)];
            out->corners[static_cast<std::size_t>(i)] =
                Vec3{br.ReadDD(prev.x), br.ReadDD(prev.y), br.ReadDD(prev.z)};
        }
        if (!out->invis_flags_absent) out->invis_flags = br.ReadBS();
    } catch (const io::BitStreamError&) {
        return false;
    }
    return true;
}

void WriteFace3dGeometry(io::BitWriter& w, const Face3dGeometry& g) {
    w.WriteB(g.invis_flags_absent);
    w.WriteB(g.corner_z_is_zero);
    w.WriteRD(g.corners[0].x);
    w.WriteRD(g.corners[0].y);
    if (!g.corner_z_is_zero) w.WriteRD(g.corners[0].z);
    for (int i = 1; i < 4; ++i) {
        const Vec3& prev = g.corners[static_cast<std::size_t>(i - 1)];
        const Vec3& c = g.corners[static_cast<std::size_t>(i)];
        w.WriteDD(c.x, prev.x);
        w.WriteDD(c.y, prev.y);
        w.WriteDD(c.z, prev.z);
    }
    if (!g.invis_flags_absent) w.WriteBS(g.invis_flags);
}

}
