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
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace dwg::rendering {

struct TtfGlyph {

    std::vector<std::vector<std::pair<double, double>>> contours;

    std::uint16_t advance = 0;
};

class TtfFont {
public:

    [[nodiscard]] static std::shared_ptr<const TtfFont> LoadFromFile(const std::string& path,
                                                                     int face_index = 0);

    [[nodiscard]] static std::shared_ptr<const TtfFont> LoadFromMemory(
        std::vector<std::uint8_t> bytes, int face_index = 0);

    [[nodiscard]] bool valid() const noexcept { return valid_; }
    [[nodiscard]] std::uint16_t units_per_em() const noexcept { return units_per_em_; }
    [[nodiscard]] std::uint16_t num_glyphs() const noexcept { return num_glyphs_; }

    [[nodiscard]] std::uint32_t FaceCount() const noexcept { return face_count_; }

    [[nodiscard]] std::uint32_t FaceIndex() const noexcept { return face_index_; }

    [[nodiscard]] std::uint16_t GlyphIndex(char32_t codepoint) const noexcept;

    [[nodiscard]] std::uint16_t AdvanceUnits(char32_t codepoint) const noexcept;

    [[nodiscard]] std::int16_t AscenderUnits() const noexcept;
    [[nodiscard]] std::int16_t DescenderUnits() const noexcept;

    [[nodiscard]] TtfGlyph Glyph(std::uint16_t glyph_index) const;

private:
    struct TableRef {
        std::uint32_t offset = 0;
        std::uint32_t length = 0;
        bool present = false;
    };

    bool Parse();
    void ParseCmap();
    bool GlyphOffset(std::uint16_t gid, std::uint32_t* begin, std::uint32_t* end) const;
    void ParseGlyph(std::uint16_t gid, TtfGlyph* out, int depth) const;

    std::vector<std::uint8_t> bytes_;
    bool valid_ = false;
    std::uint16_t units_per_em_ = 0;
    std::uint16_t num_glyphs_ = 0;
    bool loca_long_ = false;
    std::uint32_t face_count_ = 1;
    std::uint32_t face_index_ = 0;

    TableRef head_, maxp_, cmap_, loca_, glyf_, hmtx_, hhea_;

    std::uint32_t cmap_sub_offset_ = 0;
    std::uint16_t cmap_format_ = 0;
    std::uint16_t num_h_metrics_ = 0;
};

}
