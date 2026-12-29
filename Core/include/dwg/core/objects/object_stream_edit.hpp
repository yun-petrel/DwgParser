#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/model/entities/mleader_context_capture.hpp"
#include "dwg/core/objects/entity_frame_reencoder.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::format {
class ClassTable;
}

namespace dwg::core::objects {

namespace detail {

[[nodiscard]] std::optional<std::vector<std::uint8_t>> RewriteHandlesPages(
    std::span<const std::uint8_t> section,
    const std::function<std::uint64_t(std::uint64_t)>& map_offset);

}

struct ObjectStreamEditResult {
    std::vector<std::uint8_t> content;
    int total_frames = 0;
    int edited_frames = 0;
    std::vector<std::uint64_t> edited_handles;
};

[[nodiscard]] std::optional<ObjectStreamEditResult> EditObjectStream(
    std::span<const std::uint8_t> objects_content,
    std::span<const std::uint8_t> handles_content, DwgVersion version,
    const GeometryEditMap& edits, Diagnostics& diags,
    const dwg::core::format::ClassTable* classes = nullptr);

[[nodiscard]] std::optional<ObjectStreamEditResult> EditR2000ObjectStream(
    std::span<const std::uint8_t> file, const GeometryEditMap& edits, Diagnostics& diags,
    const dwg::core::format::ClassTable* classes = nullptr);

[[nodiscard]] std::optional<ObjectStreamEditResult> EditR2000ObjectStreamResizing(
    std::span<const std::uint8_t> file, const GeometryEditMap& edits, Diagnostics& diags,
    const dwg::core::format::ClassTable* classes = nullptr,
    const std::map<std::uint64_t, std::vector<std::uint8_t>>* frame_patches = nullptr);

struct R2004PlusSectionEdits {
    std::vector<std::uint8_t> objects_content;
    std::vector<std::uint8_t> handles_content;
    bool var_len = false;
    int edited_frames = 0;
    std::vector<std::uint64_t> edited_handles;
};

[[nodiscard]] std::optional<R2004PlusSectionEdits> EditR2004PlusSections(
    std::span<const std::uint8_t> source, DwgVersion version,
    const GeometryEditMap& edits, Diagnostics& diags,
    const dwg::core::format::ClassTable* classes = nullptr,
    const std::map<std::uint64_t, MLeaderObjectContextDataCapture>* mleader_context_edits =
        nullptr);

}
