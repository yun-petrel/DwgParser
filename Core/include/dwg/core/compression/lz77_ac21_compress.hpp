#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace dwg::core::compression {

[[nodiscard]] std::vector<std::uint8_t> CompressAc21(std::span<const std::uint8_t> source);

}
