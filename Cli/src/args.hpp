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
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dwg_cli {

enum class FlagFace {
    kQuery,
    kMode,
    kParameter,
};

struct FlagSpec {
    std::string_view name;
    FlagFace face;
    bool needs_value;
    bool is_artifact;
    std::string_view help;

    bool repeatable = false;
};

[[nodiscard]] const std::vector<FlagSpec>& AllFlags();

inline constexpr int kExitSuccess = 0;
inline constexpr int kExitFailure = 1;
inline constexpr int kExitUsage = 2;

struct Invocation {
    std::string input;
    std::map<std::string, std::string> values;
    std::vector<std::string> switches;

    std::map<std::string, std::vector<std::string>> repeated_values;

    [[nodiscard]] bool Has(std::string_view flag) const;
    [[nodiscard]] std::optional<std::string> Value(std::string_view flag) const;

    [[nodiscard]] const std::vector<std::string>& Values(std::string_view flag) const;
};

[[nodiscard]] bool TryParseInvocation(const std::vector<std::string>& args, Invocation& inv,
                                      int& rc);

[[nodiscard]] int ExportFaceCount(const Invocation& inv);

[[nodiscard]] int ArtifactFaceCount(const Invocation& inv);

[[nodiscard]] std::string UsageText();

[[nodiscard]] bool ParsePngViewBox(const std::string& text, double out[4], std::string& err);

[[nodiscard]] bool ParsePngFilterFile(const std::string& path,
                                      std::vector<std::string>& hidden_layers,
                                      std::vector<std::uint64_t>& hidden_handles,
                                      std::string& err);

[[nodiscard]] bool ParsePngHexHandle(const std::string& text, std::uint64_t& out,
                                     std::string& err);

[[nodiscard]] bool ParsePngPointMode(const std::string& text, int& out, std::string& err);

[[nodiscard]] bool ParsePngPointSize(const std::string& text, double& out, std::string& err);

}
