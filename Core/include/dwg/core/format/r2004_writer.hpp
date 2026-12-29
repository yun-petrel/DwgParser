#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/format/build_sections.hpp"
#include "dwg/core/format/section_transform.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::format {

class R2004Writer {
public:

    static std::optional<std::vector<std::uint8_t>> TryRecopy(
        std::span<const std::uint8_t> source, Diagnostics& diags);

    static std::optional<std::vector<std::uint8_t>> TryBuild(
        std::span<const std::uint8_t> source, Diagnostics& diags,
        const SectionTransform& transform = {});

    struct BuildRequest {
        DwgVersion version = DwgVersion::kAc1018;
        std::vector<std::uint8_t> plain_header;
        std::vector<std::uint8_t> second_header_source;
        std::vector<BuildSection> sections;

        bool second_header_from_r2007 = false;
    };
    static std::optional<std::vector<std::uint8_t>> TryBuildFromSections(
        const BuildRequest& request, Diagnostics& diags);
};

}
