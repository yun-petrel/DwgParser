#include "dwg/core/format/r2007_template.hpp"

#include <array>
#include <string_view>

namespace dwg::core::format {
namespace {

struct Entry {
    std::string_view name;
    R2007SectionAttrs attrs;
};

constexpr std::array<Entry, 14> kEntries{{

    {"AcDb:FileDepList", {256, 2, 0x6C4205CA, 0, 1}},
    {"AcDb:AppInfo", {768, 0, 0x3FA0043E, 0, 1}},
    {"AcDb:Preview", {0, 0, 0x40AA0473, 0, 1}},
    {"AcDb:SummaryInfo", {128, 0, 0x717A060F, 0, 1}},
    {"AcDb:AppInfoHistory", {0, 0, 0x96DE0737, 0, 1}},
    {"AcDb:RevHistory", {4096, 0, 0x60A205B3, 0, 4}},
    {"AcDb:AcDbObjects", {63488, 0, 0x674C05A9, 0, 4}},
    {"AcDb:ObjFreeSpace", {63488, 0, 0x77E2061F, 0, 4}},
    {"AcDb:Template", {1024, 0, 0x4A1404CE, 0, 4}},
    {"AcDb:Handles", {63488, 0, 0x3F6E0450, 0, 4}},
    {"AcDb:Classes", {63488, 0, 0x3F54045F, 0, 4}},
    {"AcDb:AuxHeader", {2048, 0, 0x54F0050A, 0, 4}},
    {"AcDb:Header", {2048, 0, 0x32B803D9, 0, 4}},

    {"", {0, 0, 0, 0, 4}},
}};

bool NameEqualsIgnoreCase(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        char x = a[i];
        char y = b[i];
        if (x >= 'A' && x <= 'Z') x = static_cast<char>(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = static_cast<char>(y - 'A' + 'a');
        if (x != y) return false;
    }
    return true;
}

}

std::optional<R2007SectionAttrs> LookupR2007SectionAttrs(std::string_view name) noexcept {
    for (const auto& e : kEntries) {
        if (e.name.empty()) continue;
        if (NameEqualsIgnoreCase(name, e.name)) return e.attrs;
    }
    return std::nullopt;
}

}
