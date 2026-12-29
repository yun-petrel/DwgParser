#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace dwg::core::objects::material_slots {

inline constexpr std::size_t kMapCount = 6;
inline constexpr std::size_t kHeaderStrings = 2;

inline constexpr const char* kMapNames[kMapCount] = {
    "diffuse", "specular", "reflection", "opacity", "bump", "refraction"};

using SourceTable = std::array<std::uint8_t, kMapCount>;

[[nodiscard]] inline std::size_t FilenameSlotCount(const SourceTable& sources) noexcept {
    std::size_t n = 0;
    for (const auto s : sources) {
        if (s == 1) ++n;
    }
    return n;
}

[[nodiscard]] inline std::size_t ExpectedStringCount(const SourceTable& sources) noexcept {
    return kHeaderStrings + FilenameSlotCount(sources);
}

}
