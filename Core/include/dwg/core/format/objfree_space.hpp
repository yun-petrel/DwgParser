#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace dwg::core::format {

struct ObjFreeSpace53Fields {
    std::uint64_t numhandles = 0;
    std::uint32_t td_lo = 0;
    std::uint32_t td_hi = 0;
};

[[nodiscard]] ObjFreeSpace53Fields ReadObjFreeSpace53Fields(
    std::span<const std::uint8_t> section);

[[nodiscard]] std::vector<std::uint8_t> BuildObjFreeSpace89(
    const ObjFreeSpace53Fields& fields);

[[nodiscard]] std::vector<std::uint8_t> DowngradeObjFreeSpace89To53(
    std::span<const std::uint8_t> in);

}
