#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/format/class_table.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::format {

[[nodiscard]] bool IsUpBridgeableFrameClass(const ClassTable& classes, std::int16_t type_code);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> BridgeFrameHeadFamilyUp(
    std::span<const std::uint8_t> frame, std::string* why, DwgVersion target);

}
