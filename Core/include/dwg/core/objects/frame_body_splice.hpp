#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace dwg::core::objects {

[[nodiscard]] bool TryReemitFrameSlot(std::span<const std::uint8_t> frame,
                                      std::int64_t slot_bit, int old_bits,
                                      std::span<const std::uint8_t> new_enc, int new_bits,
                                      std::vector<std::uint8_t>* out, std::string* why);

}
