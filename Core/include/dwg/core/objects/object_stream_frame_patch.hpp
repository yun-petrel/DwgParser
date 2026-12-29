#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::format {
class ClassTable;
}

namespace dwg::core::objects {

struct ObjectStreamFramePatchResult {
    std::vector<std::uint8_t> objects_content;
    std::vector<std::uint8_t> handles_content;
    std::vector<std::uint64_t> patched_handles;
    std::int64_t byte_delta = 0;
    bool resized = false;
};

[[nodiscard]] std::optional<ObjectStreamFramePatchResult> PatchObjectStreamFrames(
    std::span<const std::uint8_t> objects_content,
    std::span<const std::uint8_t> handles_content, DwgVersion version,
    const std::map<std::uint64_t, std::vector<std::uint8_t>>& patches, Diagnostics& diags,
    const dwg::core::format::ClassTable* classes = nullptr);

}
