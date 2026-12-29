#include "dwg/core/model/geometry.hpp"

namespace dwg::core {

double DistancePointToSegment(const Vec2& p, const Vec2& a, const Vec2& b) noexcept {
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double len_sq = dx * dx + dy * dy;
    if (len_sq <= 0.0) {

        const double px = p.x - a.x;
        const double py = p.y - a.y;
        return std::sqrt(px * px + py * py);
    }

    double t = ((p.x - a.x) * dx + (p.y - a.y) * dy) / len_sq;
    t = std::clamp(t, 0.0, 1.0);
    const double cx = a.x + t * dx;
    const double cy = a.y + t * dy;
    const double ex = p.x - cx;
    const double ey = p.y - cy;
    return std::sqrt(ex * ex + ey * ey);
}

double NormalizeAngle(double radians) noexcept {
    constexpr double kTwoPi = 6.283185307179586476925286766559;
    double a = std::fmod(radians, kTwoPi);
    if (a < 0.0) a += kTwoPi;
    return a;
}

}
