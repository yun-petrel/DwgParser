#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/diagnostics.hpp"

namespace dwg::core::format {

class R2000Writer {
public:

    static constexpr std::array<std::uint8_t, 16> kFileHeaderSentinel = {
        0x95, 0xA0, 0x4E, 0x28, 0x99, 0x82, 0x1A, 0xE5,
        0x5E, 0x41, 0xE0, 0x5F, 0x9D, 0x3A, 0x4D, 0x00,
    };

    struct SectionEntry {
        std::string name;
        std::vector<std::uint8_t> data;
        int record_number = 0;
        bool in_locator = true;
        std::optional<std::uint32_t> address_override;
    };

    static std::vector<std::uint8_t> Build(std::span<const std::uint8_t> source_header_head,
                                           std::vector<SectionEntry> sections);

    static std::optional<std::vector<std::uint8_t>> TryRecopy(
        std::span<const std::uint8_t> source, Diagnostics& diags);

    static std::optional<std::vector<std::uint8_t>> TryBuild(
        std::span<const std::uint8_t> source, Diagnostics& diags);
};

}
