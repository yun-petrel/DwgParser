#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/objects/edit_ops.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

struct LayoutAdditionFrames {
    std::uint64_t block_header_handle = 0;
    std::uint64_t block_begin_handle = 0;
    std::uint64_t block_end_handle = 0;
    std::uint64_t layout_handle = 0;
    struct Frame {
        std::uint64_t handle = 0;
        std::int16_t type_code = 0;
        std::vector<std::uint8_t> bytes;
    };
    std::vector<Frame> frames;
};

[[nodiscard]] std::optional<LayoutAdditionFrames> BuildPaperLayoutFrames(
    DwgVersion version, std::uint64_t first_handle, const std::string& layout_name,
    const std::string& paper_name, std::uint64_t control_handle, const FrameContext& ctx,
    std::string* why);

struct BlockControlEntryDelta {
    std::vector<std::uint64_t> add;
    std::vector<std::uint64_t> remove;
};

[[nodiscard]] std::optional<std::vector<std::uint8_t>> PatchBlockControlEntries(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    const BlockControlEntryDelta& delta, std::string* why);

}
