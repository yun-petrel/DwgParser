#pragma once

#include <cstdint>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/version.hpp"

namespace dwg::core::format {
class ClassTable;
}

namespace dwg::core::objects {

enum class NamedObjectStatus : std::uint8_t {
    kOutOfScope = 0,
    kReencoded = 1,
    kRefused = 2,
};

struct NamedObjectFrame {
    NamedObjectStatus status = NamedObjectStatus::kOutOfScope;
    std::vector<std::uint8_t> bytes;
    std::uint64_t own_handle = 0;
    std::int16_t raw_type_code = 0;
    std::int16_t canonical_type_code = 0;
    std::string why;

    std::string note;

    struct DesignLoss {
        std::string field;
        std::string source_value;
        std::string reason;
    };
    std::vector<DesignLoss> design_loss;
};

[[nodiscard]] bool IsNamedObjectScopeCode(std::int16_t canonical_type_code) noexcept;

struct LtypeTableOrder {
    std::vector<std::uint64_t> entries;
    std::uint64_t byblock = 0;
    std::uint64_t bylayer = 0;
};

[[nodiscard]] NamedObjectFrame ReencodeNamedObjectFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion source,
    DwgVersion target, const dwg::core::format::ClassTable* classes,
    const std::vector<std::pair<std::uint64_t, std::uint32_t>>* handle_map = nullptr,
    const LtypeTableOrder* ltype_order = nullptr, std::uint16_t legacy_codepage = 0,

    const std::set<std::uint64_t>* neutralized_handles = nullptr);

}
