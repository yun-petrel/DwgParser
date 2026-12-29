#include "dwg/rendering/lineweight.hpp"

#include <algorithm>

namespace dwg::rendering {
namespace {

constexpr int kTable[32] = {
    0, 5, 9, 13, 15, 18, 20, 25, 30, 35, 40, 50, 53, 60, 70, 80,
    90, 100, 106, 120, 140, 158, 200, 211,
     0, 0, 0, 0, 0,
     Lineweight::kByLayer, Lineweight::kByBlock, Lineweight::kDefault,
};

}

int Lineweight::HundredthsMm(int raw_code) noexcept {
    return kTable[((raw_code % 32) + 32) % 32];
}

bool Lineweight::IsInherited(int hundredths_mm) noexcept { return hundredths_mm < 0; }

int Lineweight::Pixels(int hundredths_mm, double pixels_per_millimetre) noexcept {
    if (pixels_per_millimetre <= 0.0) return 1;
    const double v =
        (hundredths_mm > 0 ? static_cast<double>(hundredths_mm) / 100.0 : 0.0) *
        pixels_per_millimetre;
    if (v >= 2147483646.0) return 2147483647;
    return std::max(1, static_cast<int>(v + 0.5) + 1);
}

}
