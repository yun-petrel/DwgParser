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

#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::format {

enum class ConvertStatus {
    kConverted = 0,
    kSameVersion,
    kTargetUnsupported,

    kContainerBridgeMissing,
    kFramesUncovered,
    kAssemblyFailed,
    kEmptyInput,
    kVersionUnreadable,
};

[[nodiscard]] const char* ConvertStatusName(ConvertStatus s) noexcept;

enum class FramePolicy {

    kStrict = 0,

    kCarryWithNamedLoss,
};

struct FrameSelection {

    bool from_handle_map = true;
};

struct FrameConvertReport {
    int frames_total = 0;
    int frames_reencoded = 0;
    int frames_carried = 0;
    int frames_rejected = 0;
    int frames_out_of_scope = 0;

    int frames_exec_byte_diff = 0;

    std::map<std::string, int> reject_by_reason;

    std::map<int, int> uncovered_types;

    std::map<int, int> carried_by_type;
};

struct FrameConvertOutcome {
    std::vector<std::uint8_t> bytes;
    FrameConvertReport report;

    ConvertStatus status = ConvertStatus::kAssemblyFailed;
    std::string blocked_reason;
    bool ok = false;
};

struct FrameConvertRequest {
    std::span<const std::uint8_t> objects;
    std::span<const std::uint8_t> handles;
    DwgVersion source = DwgVersion::kUnknown;
    DwgVersion target = DwgVersion::kUnknown;
    FrameSelection selection;
    FramePolicy policy = FramePolicy::kStrict;

    bool allow_partial_coverage_for_selftest = false;
};

[[nodiscard]] FrameConvertOutcome ConvertObjectFrames(const FrameConvertRequest& request,
                                                      Diagnostics& diags);

struct ConvertReport {
    DwgVersion source = DwgVersion::kUnknown;
    DwgVersion target = DwgVersion::kUnknown;
    ConvertStatus status = ConvertStatus::kEmptyInput;

    int frames_total = 0;
    int frames_reencoded = 0;
    int frames_carried = 0;
    int frames_rejected = 0;
    int frames_out_of_scope = 0;

    int frames_exec_byte_diff = 0;

    std::map<std::string, int> reject_by_reason;

    std::map<int, int> uncovered_types;

    std::string blocked_reason;

    std::size_t source_bytes = 0;
    std::size_t output_bytes = 0;
};

struct ConvertResult {
    std::vector<std::uint8_t> bytes;
    ConvertReport report;
};

struct ConvertOptions {

    bool allow_partial_coverage_for_selftest = false;
};

[[nodiscard]] ConvertResult ConvertDwgToVersion(std::span<const std::uint8_t> source,
                                                DwgVersion target, Diagnostics& diags,
                                                const ConvertOptions& options = {});

}
