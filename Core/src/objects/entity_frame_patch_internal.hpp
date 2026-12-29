#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/version.hpp"

namespace dwg::core::objects {

bool TryReadMs(std::span<const std::uint8_t> data, std::size_t offset,
               std::size_t& consumed, std::uint32_t& value);

bool PatchFrameLengthFields(std::vector<std::uint8_t>& bytes, std::size_t ms_consumed,
                            std::size_t umc_len, DwgVersion version,
                            std::uint32_t old_bitsize, std::size_t type_code_bits,
                            std::int64_t bitsize_delta, std::int64_t umc_delta,
                            std::uint64_t old_umc, std::string* why);

}
