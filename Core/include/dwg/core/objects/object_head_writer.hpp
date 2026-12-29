#pragma once

#include <cstdint>
#include <span>
#include <string>

#include "dwg/core/format/target_shape.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

struct ObjectHead {
    io::HandleReference own;
    std::int32_t num_reactors = 0;
    bool is_xdic_missing = false;
    bool has_ds_data = false;
    std::int64_t eed_start_bit = 0;
    std::int64_t eed_end_bit = 0;
    std::int64_t body_start_bit = 0;
};

[[nodiscard]] bool TryParseObjectHead(std::span<const std::uint8_t> data, std::int64_t start_bit,
                                      DwgVersion version, ObjectHead* out, std::string* why);

void WriteObjectHead(io::BitWriter& w, std::span<const std::uint8_t> source,
                     const ObjectHead& head, DwgVersion src_version,
                     const format::TargetShape& dst);

}
