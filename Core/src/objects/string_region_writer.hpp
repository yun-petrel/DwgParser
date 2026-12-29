#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

struct StringRegionSpan {
    bool has_strings = false;
    std::uint32_t data_size = 0;
    std::int64_t stream_start = -1;
    std::int64_t footer_start = -1;
    std::int64_t hs = -1;
};

[[nodiscard]] bool TryReadStringRegionSpan(std::span<const std::uint8_t> data, std::int64_t hs,
                                            StringRegionSpan* out, std::string* why);

[[nodiscard]] bool ReadTuStrings(std::span<const std::uint8_t> data, std::int64_t start,
                                 std::int64_t limit, std::size_t count,
                                 std::vector<std::string>* out, std::int64_t* end,
                                 std::string* why);

[[nodiscard]] bool ReadInlineTv(std::span<const std::uint8_t> data, std::int64_t at,
                                std::string* out, std::int64_t* end, std::string* why);

struct StringRegionWrite {
    bool has_strings = false;
    std::uint32_t data_size = 0;
    std::int64_t footer_start = 0;
    std::int64_t hs_local = 0;
};

[[nodiscard]] StringRegionWrite EmitStringRegion(io::BitWriter& body,
                                                 const std::vector<std::string>& strings);

[[nodiscard]] std::vector<std::uint8_t> AssembleFrameChecked(io::BitWriter& body,
                                                              const StringRegionWrite& region,
                                                              DwgVersion target,
                                                              std::string* why);

}
