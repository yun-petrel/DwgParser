#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/version.hpp"

namespace dwg::core::objects {

inline constexpr std::int16_t kProxyEntityTypeCode = 498;
inline constexpr std::int16_t kProxyObjectTypeCode = 499;

[[nodiscard]] std::optional<std::vector<std::uint8_t>> BuildMinimalProxyFrame(
    std::span<const std::uint8_t> source_frame, DwgVersion source, DwgVersion target,
    std::int16_t proxy_type, std::int16_t class_id, std::uint32_t proxy_version,
    std::span<const std::uint8_t> proxy_graphics, std::span<const std::uint8_t> proxy_data,
    std::int64_t proxy_data_bits, std::string* why);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> RebuildFrameWithoutPreview(
    std::span<const std::uint8_t> frame, DwgVersion version, std::string* why);

}
