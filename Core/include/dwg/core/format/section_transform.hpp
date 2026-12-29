#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace dwg::core::format {

struct SectionEditInput {
    std::string_view name;
    std::span<const std::uint8_t> content;
    std::span<const std::uint8_t> handles_content;

};

using SectionTransform =
    std::function<std::optional<std::vector<std::uint8_t>>(const SectionEditInput&)>;

}
