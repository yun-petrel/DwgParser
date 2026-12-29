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
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace dwg::core {

enum class StringKind {
    Text,
    FontRef,
    Path,
    ClassName,
    SymbolTable,
};

struct ExtractedString {
    std::int64_t offset = 0;
    std::string value;
    StringKind kind = StringKind::Text;
    bool from_decompressed = false;
};

class StringExtractor {
public:

    static constexpr int kMinLength = 3;

    [[nodiscard]] static std::vector<ExtractedString> Extract(
        std::span<const std::uint8_t> data, std::int64_t base_offset = 0,
        bool from_decompressed = false);

    [[nodiscard]] static StringKind ClassifyValue(std::string_view v);

    [[nodiscard]] static ExtractedString Classify(std::int64_t offset, std::string value,
                                                  bool from_decompressed);
};

}
