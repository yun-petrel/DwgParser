#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/version.hpp"

namespace dwg::core::objects {

inline constexpr char kTransplantProductMagic[] = "DWGPARSER-TRANSPLANT-PRODUCT";

[[nodiscard]] bool AppendXRecordStringItem(
    std::span<const std::uint8_t> objects, std::uint64_t ms_start, std::uint64_t frame_end,
    DwgVersion version, std::int16_t code, const std::string& text,
    std::vector<std::uint8_t>* out, std::string* why);

}
