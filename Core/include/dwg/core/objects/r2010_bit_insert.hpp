#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/version.hpp"

namespace dwg::core::objects {

[[nodiscard]] bool TryInsertBitInR2010Frame(std::span<const std::uint8_t> frame,
                                            std::int64_t insert_bit, bool value,
                                            DwgVersion target,
                                            std::vector<std::uint8_t>* out,
                                            std::string* why,
                                            std::int64_t drop_tail_pad_from = -1);

}
