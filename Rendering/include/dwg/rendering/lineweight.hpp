#pragma once

namespace dwg::rendering {

class Lineweight {
public:

    static constexpr int kByLayer = -1;

    static constexpr int kByBlock = -2;

    static constexpr int kDefault = -3;

    static constexpr double kDefaultPixelsPerMillimetre = 200.0 / 25.4;

    [[nodiscard]] static int HundredthsMm(int raw_code) noexcept;

    [[nodiscard]] static bool IsInherited(int hundredths_mm) noexcept;

    [[nodiscard]] static int Pixels(int hundredths_mm, double pixels_per_millimetre) noexcept;
};

}
