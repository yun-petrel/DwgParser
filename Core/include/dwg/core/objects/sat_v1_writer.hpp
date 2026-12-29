#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "dwg/core/io/bit_writer.hpp"

namespace dwg::core::objects::sat_v1 {

[[nodiscard]] std::vector<std::uint8_t> Obfuscate(std::string_view sat_text);

[[nodiscard]] bool WriteBlocks(io::BitWriter& w, std::string_view sat_text, std::string* why);

}
