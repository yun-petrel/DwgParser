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
#include <vector>

#include "dwg/core/objects/object_scanner.hpp"
#include "dwg/core/strings/string_extractor.hpp"

namespace dwg::core {

class Document;

[[nodiscard]] std::vector<ExtractedString> ExtractStrings(const Document& doc,
                                                          int max_length = 200);

[[nodiscard]] int StringRank(StringKind kind);

[[nodiscard]] std::vector<ClassOccurrence> ScanObjectClasses(const Document& doc);

[[nodiscard]] bool HasPreviewBitmap(const Document& doc);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> TryExtractPreview(
    const Document& doc);

}
