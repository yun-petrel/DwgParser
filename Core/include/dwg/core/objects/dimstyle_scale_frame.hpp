#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/version.hpp"

namespace dwg::core::objects {

std::optional<std::vector<std::uint8_t>> PatchDimStyleScaledFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    double k, std::string* reject_reason);

}
