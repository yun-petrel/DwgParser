#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "dwg/core/version.hpp"

namespace dwg::core::format {

struct ClassRecord {
    std::int16_t number = 0;
    std::int16_t proxy_flag = 0;
    std::string app_name;
    std::string cpp_name;
    std::string dxf_name;
    bool zombie = false;
    std::int16_t item_class_id = 0;

    std::int32_t num_instances = 0;
    std::int32_t dwg_version = 0;
    std::int32_t maint_version = 0;
    std::int32_t unknown_1 = 0;
    std::int32_t unknown_2 = 0;
};

[[nodiscard]] std::int16_t ClassFixedCodeOf(std::string_view dxf_name) noexcept;

[[nodiscard]] std::vector<std::uint8_t> EncodeClassesSection(
    std::span<const ClassRecord> records, DwgVersion target_version);

class ClassTable {
public:

    [[nodiscard]] static ClassTable Parse(std::span<const std::uint8_t> data,
                                          DwgVersion source_version);

    [[nodiscard]] bool Empty() const noexcept { return records_.empty(); }
    [[nodiscard]] const std::vector<ClassRecord>& Records() const noexcept { return records_; }

    [[nodiscard]] std::string_view NameOf(std::int16_t type_code) const noexcept;

    [[nodiscard]] std::int16_t Normalize(std::int16_t type_code) const noexcept;

    [[nodiscard]] static std::string_view CanonicalName(std::int16_t canonical_code) noexcept;

    [[nodiscard]] static ClassTable AdoptForTest(std::vector<ClassRecord> records);

private:
    std::vector<ClassRecord> records_;
};

}
