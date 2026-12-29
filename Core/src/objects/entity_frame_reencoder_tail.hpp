#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/entity_common_section.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

struct EntityChainStamp;

struct TailFrameInput {
    std::span<const std::uint8_t> data;
    std::size_t ms_start = 0;
    std::uint64_t crc_pos = 0;
    std::int64_t hs = 0;
    std::int64_t expect_geom_end = 0;
    std::int64_t delta_bits = 0;
    std::int16_t type_code = 0;
    std::uint64_t own_handle = 0;
    DwgVersion version = DwgVersion::kUnknown;
    DwgVersion dst_version = DwgVersion::kUnknown;
    const EntityCommonSection* sec = nullptr;
    bool wrote_string_region = false;

    bool table_down = false;
    std::int32_t table_cols = 0;
    std::int32_t table_rows = 0;

    bool table_up = false;
    std::int32_t table_up_cols = 0;
    std::int32_t table_up_rows = 0;
    const std::vector<bool>* table_cell_has_content = nullptr;
    io::BitWriter* bw = nullptr;
    Diagnostics* diags = nullptr;

    const EntityChainStamp* chain_stamp = nullptr;

    const EntityCommonSection* chain_write_sec = nullptr;

    bool* ac1021_tail_fix = nullptr;

    std::int64_t* delta_bits_out = nullptr;

    bool viewport_vx_stamp = false;

    std::uint64_t vx_record_handle = 0;

    std::int32_t viewport_frozen_layers = 0;

    std::uint64_t viewport_force_layer = 0;

    std::uint64_t viewport_prev = 0;
    std::uint64_t viewport_next = 0;

    std::size_t mleader_line_count = 0;
};

bool AssembleEntityFrameTail(const TailFrameInput& in, std::int64_t* local_handle_stream_bit);

}
