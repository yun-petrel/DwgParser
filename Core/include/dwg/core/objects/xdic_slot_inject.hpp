#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace dwg::core::objects {

[[nodiscard]] std::optional<std::vector<std::uint8_t>> AddXdicSlot(
    std::span<const std::uint8_t> frame, std::int64_t frame_start_abs,
    std::int64_t rl_abs, std::uint64_t dict_handle, std::string* why);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> AddXdicSlotFromFrame(
    std::span<const std::uint8_t> frame, std::int64_t rl_abs, std::uint64_t dict_handle,
    std::string* why);

}
