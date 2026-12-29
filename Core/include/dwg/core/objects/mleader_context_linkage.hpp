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

#include "dwg/core/model/matrix2d.hpp"

namespace dwg::core {

class Document;
struct MLeaderObjectContextDataCapture;

struct MLeaderContextResolution {

    MLeaderObjectContextDataCapture* context = nullptr;
    std::uint64_t context_handle = 0;
    std::string why;
};

[[nodiscard]] MLeaderContextResolution ResolveMLeaderContextData(const Document& doc,
                                                                 std::uint64_t mleader_handle);

[[nodiscard]] MLeaderContextResolution ResolveMLeaderContextData(Document& doc,
                                                                 std::uint64_t mleader_handle);

bool ApplyMLeaderTransformWithExternalContext(Document& doc, std::uint64_t mleader_handle,
                                              const Matrix2d& m, std::string* why = nullptr);

}
