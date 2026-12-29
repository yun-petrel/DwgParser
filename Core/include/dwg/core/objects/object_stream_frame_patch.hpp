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
