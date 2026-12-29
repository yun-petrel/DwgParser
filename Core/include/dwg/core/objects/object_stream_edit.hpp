// DwgParser - Copyright (C) 2026 yun-petrel
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as published
// by the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.
//
// SPDX-License-Identifier: AGPL-3.0-or-later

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
