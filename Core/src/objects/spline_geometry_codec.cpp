#include "dwg/core/objects/spline_geometry_codec.hpp"

namespace dwg::core::objects {
namespace {

[[nodiscard]] bool ReadsSplineFlags(DwgVersion version) noexcept {
    return static_cast<std::uint16_t>(version) >=
           static_cast<std::uint16_t>(DwgVersion::kAc1027);
}

}

bool TryParseSplineGeometry(io::BitReader& br, DwgVersion version,
                            SplineGeometry* out) {
    if (out == nullptr) return false;
    try {
        out->scenario = static_cast<std::int32_t>(br.ReadBL());
        out->flags1 = 0;
        out->knot_param = 0;
        if (ReadsSplineFlags(version)) {
            out->flags1 = static_cast<std::int32_t>(br.ReadBL());
            out->knot_param = static_cast<std::int32_t>(br.ReadBL());
        }
        out->degree = static_cast<std::int32_t>(br.ReadBL());

        long long effective = out->scenario;
        if (ReadsSplineFlags(version)) {
            if ((out->flags1 & 1) != 0) effective = 2;
            if (out->knot_param == 15) effective = 1;
        }
        out->nurbs_branch = (effective & 1) != 0;

        if (out->nurbs_branch) {
            out->rational = br.ReadB();
            out->closed = br.ReadB();
            out->periodic = br.ReadB();
            out->knot_tolerance = br.ReadBD();
            out->control_tolerance = br.ReadBD();
            const std::int32_t num_knots = static_cast<std::int32_t>(br.ReadBL());
            const std::int32_t num_ctrl = static_cast<std::int32_t>(br.ReadBL());
            const bool weighted = br.ReadB();
            if (num_knots < 0 || num_knots > 100000 || num_ctrl < 0 || num_ctrl > 100000) {
                return false;
            }
            out->knots.reserve(static_cast<std::size_t>(num_knots));
            for (std::int32_t i = 0; i < num_knots; ++i) out->knots.push_back(br.ReadBD());
            out->control_points.reserve(static_cast<std::size_t>(num_ctrl));
            out->weights.clear();
            if (weighted) out->weights.reserve(static_cast<std::size_t>(num_ctrl));
            for (std::int32_t i = 0; i < num_ctrl; ++i) {
                double px = 0.0, py = 0.0, pz = 0.0;
                br.Read3BD(px, py, pz);
                out->control_points.push_back(Vec3{px, py, pz});
                if (weighted) out->weights.push_back(br.ReadBD());
            }
        } else {
            out->fit_tolerance = br.ReadBD();
            br.Read3BD(out->begin_tangent.x, out->begin_tangent.y, out->begin_tangent.z);
            br.Read3BD(out->end_tangent.x, out->end_tangent.y, out->end_tangent.z);
            const std::int32_t num_fit = static_cast<std::int32_t>(br.ReadBL());
            if (num_fit < 0 || num_fit > 100000) return false;
            out->fit_points.reserve(static_cast<std::size_t>(num_fit));
            for (std::int32_t i = 0; i < num_fit; ++i) {
                double px = 0.0, py = 0.0, pz = 0.0;
                br.Read3BD(px, py, pz);
                out->fit_points.push_back(Vec3{px, py, pz});
            }
        }
    } catch (const io::BitStreamError&) {
        return false;
    }
    return true;
}

void WriteSplineGeometry(io::BitWriter& w, DwgVersion version, const SplineGeometry& g) {
    const bool r2013_plus = ReadsSplineFlags(version);
    w.WriteBL(static_cast<std::uint32_t>(g.scenario));
    if (r2013_plus) {
        w.WriteBL(static_cast<std::uint32_t>(g.flags1));
        w.WriteBL(static_cast<std::uint32_t>(g.knot_param));
    }
    w.WriteBL(static_cast<std::uint32_t>(g.degree));

    if (g.nurbs_branch) {
        w.WriteB(g.rational);
        w.WriteB(g.closed);
        w.WriteB(g.periodic);
        w.WriteBD(g.knot_tolerance);
        w.WriteBD(g.control_tolerance);
        w.WriteBL(static_cast<std::uint32_t>(g.knots.size()));
        w.WriteBL(static_cast<std::uint32_t>(g.control_points.size()));
        w.WriteB(!g.weights.empty());
        for (const double k : g.knots) w.WriteBD(k);
        for (std::size_t i = 0; i < g.control_points.size(); ++i) {
            w.Write3BD(g.control_points[i].x, g.control_points[i].y, g.control_points[i].z);
            if (!g.weights.empty()) w.WriteBD(g.weights[i]);
        }
    } else {
        w.WriteBD(g.fit_tolerance);
        w.Write3BD(g.begin_tangent.x, g.begin_tangent.y, g.begin_tangent.z);
        w.Write3BD(g.end_tangent.x, g.end_tangent.y, g.end_tangent.z);
        w.WriteBL(static_cast<std::uint32_t>(g.fit_points.size()));
        for (const auto& p : g.fit_points) w.Write3BD(p.x, p.y, p.z);
    }
}

void NormalizeSplineHeaderForUplift(DwgVersion src, DwgVersion dst, SplineGeometry* g) {
    if (g == nullptr) return;
    if (static_cast<std::uint16_t>(src) >=
        static_cast<std::uint16_t>(DwgVersion::kAc1027)) {
        return;
    }
    if (static_cast<std::uint16_t>(dst) <
        static_cast<std::uint16_t>(DwgVersion::kAc1027)) {
        return;
    }
    if (g->nurbs_branch) {

        g->flags1 = 0;
        g->knot_param = 15;
        return;
    }
    g->scenario = 1;
    g->flags1 = 9;
    g->knot_param = 0;
}

}
