#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace dwg::core {

struct ClassOccurrence {
    std::string class_name;
    int count = 0;
};

class ObjectScanner {
public:

    [[nodiscard]] static std::vector<ClassOccurrence> ScanClasses(
        std::span<const std::uint8_t> data);
};

}
