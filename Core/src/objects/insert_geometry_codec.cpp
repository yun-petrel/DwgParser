#include "dwg/core/objects/insert_geometry_codec.hpp"

namespace dwg::core::objects {

bool TryParseInsertGeometry(io::BitReader& br, DwgVersion version,
                            bool is_minsert, InsertGeometry* out) {
    if (out == nullptr) return false;
    try {
        double px = 0.0, py = 0.0, pz = 0.0;
        br.Read3BD(px, py, pz);
        out->position = Vec3{px, py, pz};

        const std::uint8_t scale_flag = br.ReadBB();
        out->scale_flag = scale_flag;
        double sx = 1.0, sy = 1.0, sz = 1.0;
        switch (scale_flag) {
            case 0:
                sx = br.ReadRD();
                sy = br.ReadDD(sx);
                sz = br.ReadDD(sx);
                break;
            case 1:
                sy = br.ReadDD(1.0);
                sz = br.ReadDD(1.0);
                break;
            case 2:
                sx = br.ReadRD();
                sy = sx;
                sz = sx;
                break;
            case 3:
                break;
            default:
                return false;
        }
        out->scale_x = sx;
        out->scale_y = sy;
        out->scale_z = sz;

        out->rotation = br.ReadBD();

        double ex = 0.0, ey = 0.0, ez = 1.0;
        br.Read3BD(ex, ey, ez);
        out->extrusion = Vec3{ex, ey, ez};

        out->has_attribs = br.ReadB();
        if (out->has_attribs && version != DwgVersion::kAc1015) {
            out->num_owned = br.ReadBL();
        }
        out->is_minsert = is_minsert;
        if (is_minsert) {
            out->num_columns = br.ReadBS();
            out->num_rows = br.ReadBS();
            out->column_spacing = br.ReadBD();
            out->row_spacing = br.ReadBD();
        }
    } catch (const io::BitStreamError&) {
        return false;
    }
    return true;
}

void WriteInsertGeometry(io::BitWriter& w, DwgVersion version,
                         const InsertGeometry& g) {
    w.Write3BD(g.position.x, g.position.y, g.position.z);

    w.WriteBB(static_cast<std::uint8_t>(g.scale_flag & 0x3));
    switch (g.scale_flag) {
        case 0:
            w.WriteRD(g.scale_x);
            w.WriteDD(g.scale_y, g.scale_x);
            w.WriteDD(g.scale_z, g.scale_x);
            break;
        case 1:
            w.WriteDD(g.scale_y, 1.0);
            w.WriteDD(g.scale_z, 1.0);
            break;
        case 2:
            w.WriteRD(g.scale_x);
            break;
        case 3:
        default:
            break;
    }

    w.WriteBD(g.rotation);
    w.Write3BD(g.extrusion.x, g.extrusion.y, g.extrusion.z);

    w.WriteB(g.has_attribs);
    if (g.has_attribs && version != DwgVersion::kAc1015) {
        w.WriteBL(static_cast<std::uint32_t>(g.num_owned));
    }
    if (g.is_minsert) {
        w.WriteBS(g.num_columns);
        w.WriteBS(g.num_rows);
        w.WriteBD(g.column_spacing);
        w.WriteBD(g.row_spacing);
    }
}

}
