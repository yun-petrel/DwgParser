#pragma once

#include <string>

namespace dwg::rendering {

struct TextAdvance {

    static double EstimateEm(const std::string& s);
};

}
