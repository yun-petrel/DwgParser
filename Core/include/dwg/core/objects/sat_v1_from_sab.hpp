#pragma once

#include <cstdint>
#include <span>
#include <string>

namespace dwg::core::objects::sat_v1_from_sab {

[[nodiscard]] bool TryConvert(std::span<const std::uint8_t> sab, std::int16_t entity_type,
                              std::string* sat_text, std::string* why);

}
