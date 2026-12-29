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
#include <string>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/model/geometry.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core {
class Diagnostics;
}

namespace dwg::core::objects {

struct TextGeometry {
    std::uint8_t data_flags = 0xFF;
    double elevation = 0.0;
    double insertion_x = 0.0;
    double insertion_y = 0.0;
    double alignment_x = 0.0;
    double alignment_y = 0.0;
    Vec3 extrusion{0.0, 0.0, 1.0};
    double thickness = 0.0;
    double oblique = 0.0;
    double rotation = 0.0;
    double height = 0.0;
    double width_factor = 1.0;
    std::string value;
    bool value_trailing_nul = false;
    std::int16_t gen = 0;
    std::int16_t halign = 0;
    std::int16_t valign = 0;
};

struct AttribTailGeometry {
    std::string tag;
    bool tag_trailing_nul = false;
    std::uint8_t locked_in_block = 0;
    std::uint8_t mtext_type = 0;
    std::int16_t field_length = 0;
    std::uint8_t flags = 0;
    bool lock_position = false;
    std::uint8_t keep_duplicate = 0;
    std::string prompt;
    bool prompt_trailing_nul = false;
};

[[nodiscard]] bool TryParseTextFrame(io::BitReader& br, io::BitReader* strings,
                                     TextGeometry* out);

[[nodiscard]] bool TryParseAttribFrame(io::BitReader& br, io::BitReader* strings,
                                       DwgVersion version, bool is_attdef,
                                       TextGeometry* out, AttribTailGeometry* tail);

void WriteTextFrame(io::BitWriter& w, DwgVersion version, const TextGeometry& g,
                    Diagnostics* diags = nullptr);

void WriteAttribFrame(io::BitWriter& w, DwgVersion version, bool is_attdef,
                      const TextGeometry& g, const AttribTailGeometry& tail,
                      Diagnostics* diags = nullptr);

}
