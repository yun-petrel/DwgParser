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
#include <span>
#include <string>
#include <vector>

#include "dwg/core/version.hpp"

namespace dwg::core {
class Document;
}

namespace dwg::core::objects {

[[nodiscard]] std::uint64_t ModelSpaceBlockHandle(const Document& doc);

[[nodiscard]] std::map<std::uint64_t, std::string> LayoutDisplayNames(const Document& doc);

struct ViewFitPlan {
    std::uint64_t vport_handle = 0;
    double view_size = 0;
    double view_width = 0;
    double center_x = 0;
    double center_y = 0;
    std::int64_t size_bit = -1;
    std::int64_t width_bit = -1;
    std::int64_t center_bit = -1;
};

[[nodiscard]] bool PlanViewFit(const Document& doc, double margin, ViewFitPlan* plan,
                               std::string* why);

[[nodiscard]] bool BuildFittedVportFrame(std::span<const std::uint8_t> frame,
                                         std::int64_t frame_start_bit,
                                         const ViewFitPlan& plan,
                                         std::vector<std::uint8_t>* out, std::string* why);

[[nodiscard]] bool BuildRenamedLayoutFrame(std::span<const std::uint8_t> frame,
                                           std::int64_t frame_start_bit,
                                           std::int64_t name_bit_abs,
                                           const std::string& new_name_utf8,
                                           const std::string& expect_current_utf8,
                                           std::uint16_t codepage,
                                           std::vector<std::uint8_t>* out,
                                           std::string* why);

[[nodiscard]] bool BuildRenamedLayoutFrameStreamed(
    DwgVersion version, std::span<const std::uint8_t> frame,
    std::int64_t frame_start_bit, std::int64_t string_stream_start_bit,
    const std::string& new_name_utf8, const std::string& expect_current_utf8,
    std::vector<std::uint8_t>* out, std::string* why);

}
