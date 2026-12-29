#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/version.hpp"

namespace dwg::core::objects {

enum class EntityStyleSlot : std::uint8_t {
    kTextStyle,
    kDimStyle,
    kTableStyle,
};

[[nodiscard]] std::optional<std::vector<std::uint8_t>> PatchEntityColorFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    std::int16_t color, std::string* reject_reason);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> PatchEntityLineWeightFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    std::int16_t raw, std::string* reject_reason);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> PatchEntityLinetypeFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    std::uint8_t ltype_flags, std::uint64_t ltype_handle, std::string* reject_reason);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> PatchEntityStyleHandleFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    EntityStyleSlot slot, std::uint64_t new_style_handle, std::string* reject_reason);

struct LayerRecordPatch {
    bool has_locked = false;
    bool locked = false;
    bool has_on = false;
    bool on = true;
    bool has_frozen = false;
    bool frozen = false;
    bool has_color = false;
    std::int16_t color = 0;
    bool has_ltype = false;
    std::uint64_t ltype_handle = 0;
};

[[nodiscard]] std::optional<std::vector<std::uint8_t>> PatchLayerRecordFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    const LayerRecordPatch& patch, std::string* reject_reason);

}
