#pragma once

#include <cmath>

namespace dwg::rendering {

inline constexpr double kArcTwoPi = 6.283185307179586476925286766559;

[[nodiscard]] inline double NormalizeSweepPositive(double sweep) noexcept {
    if (!std::isfinite(sweep)) return std::nan("");

    double s = std::fmod(sweep, kArcTwoPi);
    if (!(s > 0.0)) s += kArcTwoPi;
    return s;
}

[[nodiscard]] inline double NormalizeSweepPositive(double sweep,
                                                   bool zero_means_full_circle) noexcept {
    if (!zero_means_full_circle && sweep == 0.0) return 0.0;
    return NormalizeSweepPositive(sweep);
}

[[nodiscard]] inline double SweepBetween(double start_angle, double end_angle) noexcept {
    double sweep = end_angle - start_angle;
    if (!std::isfinite(sweep)) return std::nan("");
    if (sweep < 0.0) {
        sweep = std::fmod(sweep, kArcTwoPi);
        if (sweep < 0.0) sweep += kArcTwoPi;
    }
    if (sweep <= 0.0) sweep = kArcTwoPi;
    return sweep;
}

}
