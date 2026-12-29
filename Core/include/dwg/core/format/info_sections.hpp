#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/format/build_sections.hpp"
#include "dwg/core/format/version_conversion.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::format {

enum class InfoDialect {
    kR18,
    kR2007,
    kR2010,
};

[[nodiscard]] InfoDialect InfoDialectOf(DwgVersion version) noexcept;

[[nodiscard]] std::optional<std::vector<std::uint8_t>> ReencodeAppInfo(
    std::span<const std::uint8_t> content, DwgVersion source, DwgVersion target);

[[nodiscard]] std::vector<std::uint8_t> AdaptAuxHeader(
    std::span<const std::uint8_t> content, DwgVersion source, DwgVersion target);

[[nodiscard]] bool ReencodeTargetInfoSections(std::vector<BuildSection>& sections, DwgVersion source,
                                             DwgVersion target, Diagnostics& diags,
                                             ConvertStats* stats);

}
