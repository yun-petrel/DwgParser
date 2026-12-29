#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace dwg::core::compression {

struct LocatedChunk {

    std::uint64_t offset = 0;

    std::vector<std::uint8_t> decoded;

    int matched_names = 0;
};

[[nodiscard]] std::vector<LocatedChunk> FindSystemChunks(std::span<const std::uint8_t> file);

[[nodiscard]] int CountSectionMarkers(std::span<const std::uint8_t> data);

}
