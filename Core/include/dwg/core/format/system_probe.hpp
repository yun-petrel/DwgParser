#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/format/section.hpp"

namespace dwg::core::format {

[[nodiscard]] std::vector<Section> ProbeSectionsFromSystemArea(
    std::span<const std::uint8_t> file, std::uint32_t system_area_address, Diagnostics& diags);

}
