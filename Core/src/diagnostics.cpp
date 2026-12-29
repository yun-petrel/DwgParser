#include "dwg/core/diagnostics.hpp"

#include <sstream>

namespace dwg::core {
namespace {

std::string_view SeverityTag(DiagnosticSeverity s) noexcept {
    switch (s) {
        case DiagnosticSeverity::kInfo: return "INFO";
        case DiagnosticSeverity::kWarning: return "WARN";
        case DiagnosticSeverity::kError: return "ERROR";
    }
    return "?";
}

}

std::size_t Diagnostics::CountOf(DiagnosticSeverity severity) const noexcept {
    std::size_t n = 0;
    for (const auto& d : items_)
        if (d.severity == severity) ++n;
    return n;
}

std::string Diagnostics::ToText() const {
    std::ostringstream os;
    for (const auto& d : items_) {
        os << '[' << SeverityTag(d.severity) << ']';
        if (d.file_offset) {
            os << " @0x" << std::hex << *d.file_offset << std::dec;
        }
        os << ' ' << d.message << '\n';
    }
    return os.str();
}

}
