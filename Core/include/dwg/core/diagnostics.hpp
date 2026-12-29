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
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dwg::core {

enum class DiagnosticSeverity : std::uint8_t {
    kInfo = 0,
    kWarning = 1,
    kError = 2,
};

struct Diagnostic {
    DiagnosticSeverity severity = DiagnosticSeverity::kError;

    std::optional<std::uint64_t> file_offset;
    std::string message;
};

class Diagnostics {
public:
    void Add(DiagnosticSeverity severity, std::string message,
             std::optional<std::uint64_t> file_offset = std::nullopt) {
        items_.push_back(Diagnostic{severity, file_offset, std::move(message)});
    }

    void Info(std::string message, std::optional<std::uint64_t> off = std::nullopt) {
        Add(DiagnosticSeverity::kInfo, std::move(message), off);
    }
    void Warn(std::string message, std::optional<std::uint64_t> off = std::nullopt) {
        Add(DiagnosticSeverity::kWarning, std::move(message), off);
    }
    void Error(std::string message, std::optional<std::uint64_t> off = std::nullopt) {
        Add(DiagnosticSeverity::kError, std::move(message), off);
    }

    [[nodiscard]] const std::vector<Diagnostic>& Items() const noexcept { return items_; }
    [[nodiscard]] bool Empty() const noexcept { return items_.empty(); }
    [[nodiscard]] std::size_t Count() const noexcept { return items_.size(); }

    [[nodiscard]] std::size_t CountOf(DiagnosticSeverity severity) const noexcept;

    [[nodiscard]] bool HasErrors() const noexcept {
        return CountOf(DiagnosticSeverity::kError) > 0;
    }

    void Clear() noexcept { items_.clear(); }

    [[nodiscard]] std::string ToText() const;

private:
    std::vector<Diagnostic> items_;
};

}
