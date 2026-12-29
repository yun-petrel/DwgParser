#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/entity_common_section.hpp"

namespace dwg::core::objects {

void WriteVersionDeltaCommonSection(io::BitWriter& bw, std::span<const std::uint8_t> data,
                                    const EntityCommonSection& sec, DwgVersion source,
                                    DwgVersion target, std::int64_t hs,
                                    CommonSectionLoss* loss);

[[nodiscard]] bool FinishFrameWithHandleStreamGrowth(
    io::BitWriter& w, std::int64_t frame_base, std::int64_t crc_bit,
    std::size_t ms_consumed, std::size_t umc_len, bool source_r2010,
    std::uint64_t own_handle, std::int16_t type_code, Diagnostics& diags,
    std::vector<std::uint8_t>* bytes, bool* resized);

[[nodiscard]] std::vector<std::uint8_t> AssembleCrossFamilyFrame(
    io::BitWriter& body, std::size_t ms_consumed, bool dst_r2010,
    std::int64_t local_handle_stream_bit, bool pad_one = false);

[[nodiscard]] bool FinishVariableLengthSameFamilyFrame(
    io::BitWriter& w, std::size_t ms_consumed, std::size_t umc_len, bool source_r2010,
    std::int64_t delta_bits, std::int64_t source_bitsize, std::size_t type_code_bits,
    std::int16_t type_code, Diagnostics& diags, std::vector<std::uint8_t>* bytes,
    bool* resized, std::int64_t local_handle_stream_bit = -1, bool pad_one = false);

}
