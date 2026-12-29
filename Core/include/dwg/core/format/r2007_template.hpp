#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace dwg::core::format {

struct R2007SectionAttrs {
    std::int64_t max_size = 0;
    std::int64_t encrypted = 0;
    std::int64_t hashcode = 0;
    std::int64_t unknown = 0;
    std::int64_t encoded = 4;
};

[[nodiscard]] std::optional<R2007SectionAttrs> LookupR2007SectionAttrs(
    std::string_view name) noexcept;

}
