#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace dwg::rendering {

[[nodiscard]] std::vector<std::uint8_t> CompressZlib(std::span<const std::uint8_t> data);

}
