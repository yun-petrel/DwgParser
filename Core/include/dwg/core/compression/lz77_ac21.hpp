#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace dwg::core::compression {

struct Lz77Ac21Result {
    std::vector<std::uint8_t> output;

    std::string error;
};

[[nodiscard]] std::optional<Lz77Ac21Result> DecompressAc21(std::span<const std::uint8_t> source,
                                                           std::size_t decompressed_size);

}
