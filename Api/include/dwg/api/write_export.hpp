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
#include <string>
#include <utility>
#include <vector>

#include "dwg/api/database.hpp"

namespace dwg::api {

enum class WriteResult : std::uint8_t {
    kOk = 0,

    kVersionUnsupported,

    kReadFailed,

    kBuildFailed,

    kWriteFailed,
};

[[nodiscard]] const char* WriteResultName(WriteResult r) noexcept;

[[nodiscard]] WriteResult WriteSameContentFile(const std::string& source_path,
                                               const std::string& out_path,
                                               std::string* out_detail);

[[nodiscard]] WriteResult RebuildSameContent(const std::vector<std::uint8_t>& source,
                                             std::vector<std::uint8_t>* out_bytes,
                                             std::string* error);

struct VertexEditOp {
    enum class Kind : std::uint8_t { kInsert, kRemove, kSetClosed };
    Kind kind = Kind::kInsert;
    int index = 0;
    double x = 0.0;
    double y = 0.0;
    double bulge = 0.0;
    double start_width = 0.0;
    double end_width = 0.0;
    bool closed = false;
};

struct EntityGeometryEdit {
    std::uint64_t handle = 0;
    std::map<std::string, double> scalars;

    std::map<std::string, std::string> strings;

    std::vector<VertexEditOp> vertex_ops;

    bool has_transform = false;
    double transform_m11 = 1.0;
    double transform_m12 = 0.0;
    double transform_m21 = 0.0;
    double transform_m22 = 1.0;
    double transform_ox = 0.0;
    double transform_oy = 0.0;
};

struct HeaderVarOverride {
    enum class Kind : std::uint8_t { kHandle, kReal, kInt };
    Kind kind = Kind::kReal;
    std::string name;
    std::uint64_t handle_code = 0;
    std::uint64_t handle_value = 0;
    double real = 0.0;
    std::int64_t integer = 0;
};

struct SummaryInfoOverride {
    std::string title;
    std::string subject;
    std::string author;
    std::string keywords;
    std::string comments;
    std::string hyperlink_base;
    std::vector<std::pair<std::string, std::string>> custom_properties;
};

[[nodiscard]] bool IsTextValuedEditField(const std::string& field) noexcept;

[[nodiscard]] bool IsVertexValuedEditField(const std::string& field) noexcept;

[[nodiscard]] bool ParseVertexEditField(const std::string& field, const std::string& value,
                                        VertexEditOp* out_op, std::string* error);

[[nodiscard]] WriteResult WriteEditedFile(const std::string& source_path,
                                          const std::string& out_path,
                                          const std::vector<EntityGeometryEdit>& edits,
                                          std::string* out_detail,
                                          const std::vector<HeaderVarOverride>* header_overrides =
                                              nullptr,
                                          const SummaryInfoOverride* summary_info = nullptr);

[[nodiscard]] WriteResult WriteSummaryInfoFile(const std::string& source_path,
                                               const std::string& out_path,
                                               const SummaryInfoOverride& summary_info,
                                               std::string* out_detail = nullptr);

[[nodiscard]] WriteResult WriteHeaderOverridesFile(const std::string& source_path,
                                                   const std::string& out_path,
                                                   const std::vector<HeaderVarOverride>& overrides,
                                                   std::string* out_detail = nullptr);

struct CurrentStyleNames {
    std::string layer;
    std::string dimstyle;
    std::string textstyle;
};

[[nodiscard]] std::vector<HeaderVarOverride> BuildCurrentStyleHeaderOverrides(
    const dwg::api::Database& db, const CurrentStyleNames& names);

}
