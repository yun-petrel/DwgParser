#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/format/class_table.hpp"

namespace dwg::core::format {

[[nodiscard]] bool IsBridgeableFrameClass(const ClassTable& classes, std::int16_t type_code);

enum class BridgeTargetLane {
    kR2007 = 0,
    kR2004 = 1,
    kR2000 = 2,
};

[[nodiscard]] std::optional<std::vector<std::uint8_t>> BridgeFrameHeadFamily(
    std::span<const std::uint8_t> frame, std::string* why,
    BridgeTargetLane lane = BridgeTargetLane::kR2007);

}
