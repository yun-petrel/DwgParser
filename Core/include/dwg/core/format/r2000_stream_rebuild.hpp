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
