#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/objects/object_stream_emitter.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::format {

struct R2000AssemblerSegment {
    enum class Kind : std::uint8_t {
        kLocatorSection,
        kObjectStream,
        kGap,
    };
    Kind kind = Kind::kLocatorSection;
    std::string name;
    int record_number = 0;

    std::optional<std::uint32_t> address_override;
    std::vector<std::uint8_t> data;

    std::vector<objects::ObjectStreamFrame> frames;

    bool encode_handles = false;
};

struct R2000AssemblerInput {

    std::array<std::uint8_t, 0x15> header_head{};

    DwgVersion version = DwgVersion::kAc1015;

    bool regenerate_second_header = false;
    std::vector<R2000AssemblerSegment> segments;
};

[[nodiscard]] std::optional<std::vector<std::uint8_t>> AssembleR2000Container(
    const R2000AssemblerInput& input, Diagnostics& diags);

[[nodiscard]] std::optional<R2000AssemblerInput> DecomposeR2000Container(
    std::span<const std::uint8_t> file, Diagnostics& diags, bool regenerate_handles = false,
    bool regenerate_second_header = false);

}
