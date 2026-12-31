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

#include "dwg/core/format/r2010plus_writer_base.hpp"

namespace dwg::core::format {

class R2010Writer final : public R2010PlusWriterBase<R2010Writer> {
public:
    static constexpr DwgVersion kVersion = DwgVersion::kAc1024;
    static constexpr const char* kName = "R2010Writer";

    static constexpr std::uint8_t PlainHeaderMaintenance() noexcept { return 0x06; }

    static constexpr std::uint8_t WriterMaintenance() noexcept { return 0xFF; }
};

extern template class R2010PlusWriterBase<R2010Writer>;

}
