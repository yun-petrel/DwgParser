#include "dwg/rendering/dash_sampler.hpp"

#include <cmath>

namespace dwg::rendering {
namespace {

double PositiveMod(double v, double m) noexcept {
    double r = std::fmod(v, m);
    if (r < 0.0) r += m;
    return r;
}

}

double DashSampler::CenteredPhase(std::span<const double> pattern, double total_len) noexcept {
    if (pattern.empty() || total_len <= 0.0) return 0.0;
    double period = 0.0;
    for (const double d : pattern) period += std::abs(d);
    if (period <= 0.0) return 0.0;
    const double mid = PositiveMod(total_len / 2.0, period);
    double best = period;
    double acc = 0.0;
    for (const double d : pattern) {
        const double len = std::abs(d);

        const double delta = PositiveMod(acc + len / 2.0 - mid, period);
        if (delta < best) best = delta;
        acc += len;
    }
    return best < period ? best : 0.0;
}

void DashSampler::Advance(std::span<const double> pattern, double offset, std::size_t& index,
                          double& remaining) noexcept {
    if (pattern.empty() || offset <= 0.0) return;
    index %= pattern.size();
    if (remaining <= 0.0) remaining = std::abs(pattern[index]);
    double d = offset;
    int guard = 0;
    const int limit = static_cast<int>(pattern.size()) * 4 + 64;
    while (d > 0.0 && guard++ < limit) {
        if (remaining <= 1e-12) {
            index = (index + 1) % pattern.size();
            remaining = std::abs(pattern[index]);
            continue;
        }
        if (d < remaining) {
            remaining -= d;
            break;
        }
        d -= remaining;
        index = (index + 1) % pattern.size();
        remaining = std::abs(pattern[index]);
    }
}

}
