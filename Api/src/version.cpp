#include "dwg/api/version.hpp"

#include "dwg/core/version.hpp"

namespace dwg::api {
namespace {

constexpr dwg::core::DwgVersion ToCore(DwgVersion v) noexcept {
    return static_cast<dwg::core::DwgVersion>(static_cast<std::uint16_t>(v));
}

constexpr DwgVersion ToApi(dwg::core::DwgVersion v) noexcept {
    return static_cast<DwgVersion>(static_cast<std::uint16_t>(v));
}

}

DwgVersion MinimumSupportedVersion() noexcept {
    return ToApi(dwg::core::kMinimumSupported);
}

std::array<DwgVersion, 6> SupportedVersions() noexcept {
    const auto core_versions = dwg::core::SupportedVersions();
    std::array<DwgVersion, 6> out{};
    for (std::size_t i = 0; i < out.size(); ++i) out[i] = ToApi(core_versions[i]);
    return out;
}

bool IsSupportedVersion(DwgVersion v) noexcept {
    return dwg::core::IsSupportedVersion(ToCore(v));
}

bool IsR2000(DwgVersion v) noexcept { return dwg::core::IsR2000(ToCore(v)); }
bool IsR2004Plus(DwgVersion v) noexcept { return dwg::core::IsR2004Plus(ToCore(v)); }
bool IsR2007Plus(DwgVersion v) noexcept { return dwg::core::IsR2007Plus(ToCore(v)); }
bool IsR2010Plus(DwgVersion v) noexcept { return dwg::core::IsR2010Plus(ToCore(v)); }

std::string GetVersionName(DwgVersion v) {
    return std::string(dwg::core::GetVersionName(ToCore(v)));
}

std::string ToSignatureString(DwgVersion v) {
    if (v == DwgVersion::kUnknown) return {};
    return std::string(dwg::core::VersionSignature(ToCore(v)));
}

std::string GetVersionLabel(DwgVersion v) {

    switch (v) {
        case DwgVersion::kAc1015: return "AC1015 (AutoCAD 2000)";
        case DwgVersion::kAc1018: return "AC1018 (AutoCAD 2004)";
        case DwgVersion::kAc1021: return "AC1021 (AutoCAD 2007)";
        case DwgVersion::kAc1024: return "AC1024 (AutoCAD 2010)";
        case DwgVersion::kAc1027: return "AC1027 (AutoCAD 2013)";
        case DwgVersion::kAc1032: return "AC1032 (AutoCAD 2018)";
        default: return ToSignatureString(v);
    }
}

bool TryParseVersion(std::string_view text, DwgVersion& out) noexcept {

    std::string norm;
    norm.reserve(text.size());
    for (const char c : text) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        norm.push_back(c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c);
    }

    struct Row {
        std::string_view text;
        DwgVersion version;
    };
    constexpr Row kRows[]{

        {"AC1006", DwgVersion::kAc1006}, {"R10", DwgVersion::kAc1006},
        {"AC1009", DwgVersion::kAc1009}, {"R12", DwgVersion::kAc1009},
        {"AC1012", DwgVersion::kAc1012}, {"R13", DwgVersion::kAc1012},
        {"AC1014", DwgVersion::kAc1014}, {"R14", DwgVersion::kAc1014},
        {"AC1015", DwgVersion::kAc1015}, {"R2000", DwgVersion::kAc1015},
        {"AC1018", DwgVersion::kAc1018}, {"R2004", DwgVersion::kAc1018},
        {"AC1021", DwgVersion::kAc1021}, {"R2007", DwgVersion::kAc1021},
        {"AC1024", DwgVersion::kAc1024}, {"R2010", DwgVersion::kAc1024},
        {"AC1027", DwgVersion::kAc1027}, {"R2013", DwgVersion::kAc1027},
        {"AC1032", DwgVersion::kAc1032}, {"R2018", DwgVersion::kAc1032},
    };
    for (const auto& row : kRows) {
        if (row.text == norm) {
            out = row.version;
            return true;
        }
    }
    out = DwgVersion::kUnknown;
    return false;
}

bool VersionMirrorIsInIsomorphicWithCore() noexcept {

    constexpr std::uint16_t kAllCodes[] = {0x0000, 0x1006, 0x1009, 0x1012, 0x1014,
                                           0x1015, 0x1018, 0x1021, 0x1024, 0x1027,
                                           0x1032};
    for (const auto code : kAllCodes) {
        const auto api_v = static_cast<DwgVersion>(code);
        const auto core_v = static_cast<dwg::core::DwgVersion>(code);

        if (IsSupportedVersion(api_v) != dwg::core::IsSupportedVersion(core_v)) return false;
        if (IsR2004Plus(api_v) != dwg::core::IsR2004Plus(core_v)) return false;
        if (IsR2007Plus(api_v) != dwg::core::IsR2007Plus(core_v)) return false;
        if (IsR2010Plus(api_v) != dwg::core::IsR2010Plus(core_v)) return false;
        if (IsR2000(api_v) != dwg::core::IsR2000(core_v)) return false;
        if (GetVersionName(api_v) != std::string(dwg::core::GetVersionName(core_v))) return false;
    }
    return true;
}

}
