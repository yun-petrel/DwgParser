#include "dwg/core/version.hpp"

namespace dwg::core {
namespace {

struct VersionRow {
    DwgVersion version;
    std::string_view signature;
    std::string_view name;
};

constexpr std::array<VersionRow, 10> kRows{{
    {DwgVersion::kAc1006, "AC1006", "AutoCAD R10"},
    {DwgVersion::kAc1009, "AC1009", "AutoCAD R12"},
    {DwgVersion::kAc1012, "AC1012", "AutoCAD R13"},
    {DwgVersion::kAc1014, "AC1014", "AutoCAD R13"},
    {DwgVersion::kAc1015, "AC1015", "AutoCAD R14/2000"},
    {DwgVersion::kAc1018, "AC1018", "AutoCAD 2004/2005/2006"},
    {DwgVersion::kAc1021, "AC1021", "AutoCAD 2007/2008/2009"},
    {DwgVersion::kAc1024, "AC1024", "AutoCAD 2010/2011/2012"},
    {DwgVersion::kAc1027, "AC1027", "AutoCAD 2013/2014/2015/2016/2017"},
    {DwgVersion::kAc1032, "AC1032", "AutoCAD 2018+"},
}};

}

std::string_view GetVersionName(DwgVersion v) noexcept {
    for (const auto& row : kRows)
        if (row.version == v) return row.name;
    return "Unknown";
}

std::string_view VersionSignature(DwgVersion v) noexcept {
    for (const auto& row : kRows)
        if (row.version == v) return row.signature;
    return {};
}

DwgVersion ParseVersionSignature(std::string_view sig) noexcept {
    for (const auto& row : kRows)
        if (row.signature == sig) return row.version;
    return DwgVersion::kUnknown;
}

std::array<DwgVersion, 6> SupportedVersions() noexcept {
    return {DwgVersion::kAc1015, DwgVersion::kAc1018, DwgVersion::kAc1021,
            DwgVersion::kAc1024, DwgVersion::kAc1027, DwgVersion::kAc1032};
}

}
