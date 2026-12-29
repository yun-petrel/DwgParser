#pragma once

#include <cstddef>
#include <span>

namespace dwg::rendering {

class DashSampler {
public:

    [[nodiscard]] static double CenteredPhase(std::span<const double> pattern,
                                              double total_len) noexcept;

    static void Advance(std::span<const double> pattern, double offset, std::size_t& index,
                        double& remaining) noexcept;
};

}
