#include "dwg/core/objects/reader/entity_reader.hpp"

#include <vector>

#include "entity_reader_families.hpp"
#include "dwg/core/model/entities/ellipse.hpp"
#include "dwg/core/model/entities/spline.hpp"

namespace dwg::core::objects::families {

std::unique_ptr<Entity> ReadEllipse(io::BitReader& br, DwgVersion ,
                                    std::uint64_t handle) {
    auto el = std::make_unique<Ellipse>(handle);
    double cx = 0.0, cy = 0.0, cz = 0.0;
    br.Read3BD(cx, cy, cz);
    double mx = 0.0, my = 0.0, mz = 0.0;
    br.Read3BD(mx, my, mz);
    double ex = 0.0, ey = 0.0, ez = 1.0;
    br.Read3BD(ex, ey, ez);
    const double ratio = br.ReadBD();
    const double start_angle = br.ReadBD();
    const double end_angle = br.ReadBD();
    el->SetCenter(Vec2{cx, cy});
    el->SetElevation(cz);
    el->SetMajorAxis(Vec3{mx, my, mz});
    el->SetExtrusion(Vec3{ex, ey, ez});
    el->SetAxisRatio(ratio);
    el->SetStartAngle(start_angle);
    el->SetEndAngle(end_angle);
    return el;
}

std::unique_ptr<Entity> ReadSpline(io::BitReader& br, DwgVersion version, std::uint64_t handle) {
    auto sp = std::make_unique<Spline>(handle);
    const bool is_r2013_plus = version == DwgVersion::kAc1027 || version == DwgVersion::kAc1032;

    const std::int32_t scenario = static_cast<std::int32_t>(br.ReadBL());
    std::int32_t flags1 = 0;
    std::int32_t knot_param = 0;
    if (is_r2013_plus) {
        flags1 = static_cast<std::int32_t>(br.ReadBL());
        knot_param = static_cast<std::int32_t>(br.ReadBL());
    }
    const std::int32_t degree = static_cast<std::int32_t>(br.ReadBL());

    long long effective = scenario;
    if (is_r2013_plus) {
        if ((flags1 & 1) != 0) effective = 2;
        if (knot_param == 15) effective = 1;
    }
    const bool nurbs_branch = (effective & 1) != 0;

    sp->SetScenario(scenario);
    sp->SetFlags1(flags1);
    sp->SetKnotParam(knot_param);
    sp->SetDegree(degree);
    sp->SetIsNurbsBranch(nurbs_branch);

    if (nurbs_branch) {
        sp->SetRational(br.ReadB());
        sp->SetClosed(br.ReadB());
        sp->SetPeriodic(br.ReadB());
        sp->SetKnotTolerance(br.ReadBD());
        sp->SetControlTolerance(br.ReadBD());
        const std::int32_t num_knots = static_cast<std::int32_t>(br.ReadBL());
        const std::int32_t num_ctrl = static_cast<std::int32_t>(br.ReadBL());
        const bool weighted = br.ReadB();
        if (num_knots < 0 || num_knots > 100000 || num_ctrl < 0 || num_ctrl > 100000) {
            return nullptr;
        }
        std::vector<double> knots;
        knots.reserve(static_cast<std::size_t>(num_knots));
        for (std::int32_t i = 0; i < num_knots; ++i) knots.push_back(br.ReadBD());
        std::vector<Vec3> ctrl;
        std::vector<double> weights;
        ctrl.reserve(static_cast<std::size_t>(num_ctrl));
        if (weighted) weights.reserve(static_cast<std::size_t>(num_ctrl));
        for (std::int32_t i = 0; i < num_ctrl; ++i) {
            double px = 0.0, py = 0.0, pz = 0.0;
            br.Read3BD(px, py, pz);
            ctrl.push_back(Vec3{px, py, pz});
            if (weighted) weights.push_back(br.ReadBD());
        }
        sp->SetKnots(std::move(knots));
        sp->SetControlPoints(std::move(ctrl));
        sp->SetWeights(std::move(weights));
    } else {
        sp->SetFitTolerance(br.ReadBD());
        double bx = 0.0, by = 0.0, bz = 0.0;
        br.Read3BD(bx, by, bz);
        sp->SetBeginTangent(Vec3{bx, by, bz});
        br.Read3BD(bx, by, bz);
        sp->SetEndTangent(Vec3{bx, by, bz});
        const std::int32_t num_fit = static_cast<std::int32_t>(br.ReadBL());
        if (num_fit < 0 || num_fit > 100000) return nullptr;
        std::vector<Vec3> fit;
        fit.reserve(static_cast<std::size_t>(num_fit));
        for (std::int32_t i = 0; i < num_fit; ++i) {
            double px = 0.0, py = 0.0, pz = 0.0;
            br.Read3BD(px, py, pz);
            fit.push_back(Vec3{px, py, pz});
        }
        sp->SetFitPoints(std::move(fit));
    }
    return sp;
}

}
