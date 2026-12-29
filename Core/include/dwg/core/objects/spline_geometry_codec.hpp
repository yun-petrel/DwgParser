#pragma once

#include <cstdint>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/model/geometry.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

struct SplineGeometry {
    std::int32_t scenario = 0;
    std::int32_t flags1 = 0;
    std::int32_t knot_param = 0;
    std::int32_t degree = 0;
    bool nurbs_branch = false;

    bool rational = false;
    bool closed = false;
    bool periodic = false;
    double knot_tolerance = 0.0;
    double control_tolerance = 0.0;
    std::vector<double> knots;
    std::vector<Vec3> control_points;
    std::vector<double> weights;

    double fit_tolerance = 0.0;
    Vec3 begin_tangent{0.0, 0.0, 0.0};
    Vec3 end_tangent{0.0, 0.0, 0.0};
    std::vector<Vec3> fit_points;
};

[[nodiscard]] bool TryParseSplineGeometry(io::BitReader& br, DwgVersion version,
                                          SplineGeometry* out);

void WriteSplineGeometry(io::BitWriter& w, DwgVersion version, const SplineGeometry& g);

void NormalizeSplineHeaderForUplift(DwgVersion src, DwgVersion dst, SplineGeometry* g);

}
