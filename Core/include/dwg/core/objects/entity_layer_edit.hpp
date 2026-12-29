#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/version.hpp"

namespace dwg::core::objects {

[[nodiscard]] std::optional<std::vector<std::uint8_t>> PatchEntityLayerFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    std::uint64_t new_layer_handle, std::string* reject_reason);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> PatchLayerRecordLockedFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    bool locked, std::string* reject_reason);

}
