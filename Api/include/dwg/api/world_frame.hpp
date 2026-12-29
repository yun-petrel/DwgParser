#pragma once

#include "dwg/api/database.hpp"

namespace dwg::api {

struct WorldFrame {
    bool valid = false;
    double min_x = 0.0;
    double min_y = 0.0;
    double max_x = 0.0;
    double max_y = 0.0;

    [[nodiscard]] double Width() const noexcept { return valid ? max_x - min_x : 0.0; }
    [[nodiscard]] double Height() const noexcept { return valid ? max_y - min_y : 0.0; }
};

[[nodiscard]] WorldFrame ComputeWorldFrame(const Database& db);

}
