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
