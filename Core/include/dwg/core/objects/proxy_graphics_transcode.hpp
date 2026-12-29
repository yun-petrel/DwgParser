#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/version.hpp"

namespace dwg::core::objects {

[[nodiscard]] std::optional<std::vector<std::uint8_t>> TranscodeProxyGraphicsForTarget(
    std::span<const std::uint8_t> source_graphics, DwgVersion target, std::string* why);

}
