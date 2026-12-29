#include "dwg/core/objects/nurbs_sampler.hpp"

#include <cmath>

namespace dwg::core {
namespace {

Vec2 DeBoor(const std::vector<Vec2>& ctrl, const std::vector<double>& weights, bool weighted,
            const std::vector<double>& knots, int degree, double t) {

    int k = degree;
    for (int i = degree; i < static_cast<int>(knots.size()) - degree - 1; ++i)
        if (t >= knots[i] && t < knots[i + 1]) {
            k = i;
            break;
        }
    if (t >= knots[knots.size() - degree - 1]) k = static_cast<int>(knots.size()) - degree - 2;

    const int p = degree;

    std::vector<double> dx(static_cast<std::size_t>(p) + 1);
    std::vector<double> dy(static_cast<std::size_t>(p) + 1);
    std::vector<double> dw(static_cast<std::size_t>(p) + 1);
    for (int j = 0; j <= p; ++j) {
        const int idx = k - p + j;
        const double w = weighted ? weights[static_cast<std::size_t>(idx)] : 1.0;
        dx[static_cast<std::size_t>(j)] = ctrl[static_cast<std::size_t>(idx)].x * w;
        dy[static_cast<std::size_t>(j)] = ctrl[static_cast<std::size_t>(idx)].y * w;
        dw[static_cast<std::size_t>(j)] = w;
    }
    for (int r = 1; r <= p; ++r)
        for (int j = p; j >= r; --j) {
            const int i = k - p + j;
            const double denom = knots[static_cast<std::size_t>(i + p - r + 1)] -
                                 knots[static_cast<std::size_t>(i)];
            const double alpha = denom > 0 ? (t - knots[static_cast<std::size_t>(i)]) / denom : 0.0;
            dx[static_cast<std::size_t>(j)] = (1 - alpha) * dx[static_cast<std::size_t>(j) - 1] +
                                              alpha * dx[static_cast<std::size_t>(j)];
            dy[static_cast<std::size_t>(j)] = (1 - alpha) * dy[static_cast<std::size_t>(j) - 1] +
                                              alpha * dy[static_cast<std::size_t>(j)];
            dw[static_cast<std::size_t>(j)] = (1 - alpha) * dw[static_cast<std::size_t>(j) - 1] +
                                              alpha * dw[static_cast<std::size_t>(j)];
        }
    const double w0 = dw[static_cast<std::size_t>(p)];
    if (weighted && std::fabs(w0) > 1e-12)
        return Vec2{dx[static_cast<std::size_t>(p)] / w0, dy[static_cast<std::size_t>(p)] / w0};
    return Vec2{dx[static_cast<std::size_t>(p)], dy[static_cast<std::size_t>(p)]};
}

}

bool NurbsCanEvaluate(int degree, std::size_t ctrl_count, std::size_t knot_count) {
    return degree >= 1 && ctrl_count >= static_cast<std::size_t>(degree + 1) &&
           knot_count == ctrl_count + static_cast<std::size_t>(degree) + 1;
}

std::vector<Vec2> NurbsSample(const std::vector<Vec2>& ctrl, const std::vector<double>& knots,
                              int degree, const std::vector<double>& weights, bool rational,
                              int steps_per_span) {
    std::vector<Vec2> pts;
    if (!NurbsCanEvaluate(degree, ctrl.size(), knots.size())) return pts;
    const int m = static_cast<int>(knots.size()) - 1;
    const double u0 = knots[static_cast<std::size_t>(degree)];
    const double u1 = knots[static_cast<std::size_t>(m - degree)];
    if (!(u1 > u0)) return pts;
    bool weighted = rational && weights.size() == ctrl.size();
    for (double w : weights)
        if (!std::isfinite(w) || w <= 0.0) weighted = false;
    if (steps_per_span < 1) steps_per_span = 1;
    const int spans = m - degree - degree;
    const int total = spans * steps_per_span;
    Vec2 last{};
    bool first = true;
    for (int s = 0; s <= total; ++s) {
        const double t = u0 + (u1 - u0) * s / static_cast<double>(total);
        const Vec2 p = DeBoor(ctrl, weights, weighted, knots, degree, t);
        if (!std::isfinite(p.x) || !std::isfinite(p.y)) continue;
        if (!first && std::fabs(p.x - last.x) < 1e-12 && std::fabs(p.y - last.y) < 1e-12) continue;
        pts.push_back(p);
        last = p;
        first = false;
    }
    return pts;
}

}
