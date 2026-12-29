#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "dwg/core/diagnostics.hpp"

namespace dwg::core::format {

struct R2000FrameReplacement {
    std::uint32_t old_offset = 0;
    std::vector<std::uint8_t> bytes;
};

[[nodiscard]] std::vector<std::uint8_t> EncodeR2000ObjectMap(
    std::vector<std::pair<std::uint64_t, std::uint32_t>> pairs, bool compact_mc = false);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> RebuildR2000FileWithFrameReplacements(
    std::span<const std::uint8_t> file,
    const std::vector<R2000FrameReplacement>& replacements,
    Diagnostics& diags,
    const std::vector<std::pair<std::string, std::vector<std::uint8_t>>>* section_replacements =
        nullptr);

struct R2000FrameOp {
    enum class Kind : std::uint8_t { kReplace, kDelete, kAppend };
    Kind kind = Kind::kReplace;
    std::uint32_t old_offset = 0;
    std::uint64_t handle = 0;
    std::vector<std::uint8_t> bytes;
};

[[nodiscard]] std::optional<std::vector<std::uint8_t>> RebuildR2000FileWithFrameOps(
    std::span<const std::uint8_t> file,
    const std::vector<R2000FrameOp>& ops,
    Diagnostics& diags);

}
