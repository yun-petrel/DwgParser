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

class R2007Writer {
public:

    static std::optional<std::vector<std::uint8_t>> TryRecopy(
        std::span<const std::uint8_t> source, Diagnostics& diags);

    static std::optional<std::vector<std::uint8_t>> TryBuild(
        std::span<const std::uint8_t> source, Diagnostics& diags,
        const SectionTransform& transform = {});

    struct BuildRequest {
        std::vector<std::uint8_t> plain_header;
        std::uint64_t random_seed = 0x9E3779B97F4A7C15ULL;

        std::uint64_t crc_seed = 0;

        std::uint64_t preview_source_address = 0;
        std::vector<BuildSection> sections;
    };
    static std::optional<std::vector<std::uint8_t>> TryBuildFromSections(
        const BuildRequest& request, Diagnostics& diags);
};

}
