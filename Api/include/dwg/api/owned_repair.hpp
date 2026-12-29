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

namespace dwg::api {

enum class OwnedRepairResult : std::uint8_t {
    kOk = 0,

    kVersionUnsupported,

    kReadFailed,

    kBuildFailed,

    kWriteFailed,
};

[[nodiscard]] const char* OwnedRepairResultName(OwnedRepairResult r) noexcept;

struct OwnedRepairInfo {
    bool changed = false;
    int frames_scanned = 0;
    int duplicates_removed = 0;
    std::size_t source_bytes = 0;
    std::size_t product_bytes = 0;
};

[[nodiscard]] OwnedRepairResult WriteOwnedRepairedFile(const std::string& source_path,
                                                       const std::string& out_path,
                                                       std::string* out_detail,
                                                       OwnedRepairInfo* out_info = nullptr);

}
