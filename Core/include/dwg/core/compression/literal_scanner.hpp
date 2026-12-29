#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace dwg::core {

struct LiteralHit {
    std::int64_t offset = 0;
    std::string text;
};

class LiteralScanner {
public:

    [[nodiscard]] static std::vector<LiteralHit> Scan(
        std::span<const std::uint8_t> data, int min_length = 3);
};

}
