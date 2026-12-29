#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/entity_common_section.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

[[nodiscard]] std::optional<std::vector<std::uint8_t>> PatchViewportHandleStream(
    std::span<const std::uint8_t> frame, std::uint64_t own, std::uint64_t prev,
    std::uint64_t next, std::string* why);

[[nodiscard]] bool TranscodeEntityHandleStream(std::span<const std::uint8_t> data,
                                               std::int64_t hs_bit, std::int64_t tail_end_bit,
                                               const EntityCommonSection& sec,
                                               DwgVersion src_version, DwgVersion dst_version,
                                               std::int16_t type_code, io::BitWriter& w,
                                               std::string* why,
                                               std::size_t mleader_line_count = 0);

}
