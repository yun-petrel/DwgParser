#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace dwg::core::format {

struct BuildSection {
    std::string name;
    std::vector<std::uint8_t> content;
    int record_number = -1;
    int type_id = 0;
    std::uint32_t capacity = 0;
    std::uint32_t unknown = 1;
    std::uint32_t encrypted = 0;
    std::int64_t max_size = 0;
    std::int64_t encoded = 4;
    std::int64_t hashcode = 0;
    std::int64_t unknown64 = 0;

    std::vector<std::vector<std::uint8_t>> payloads;
};

}
