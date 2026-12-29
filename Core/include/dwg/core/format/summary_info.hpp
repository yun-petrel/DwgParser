#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/version.hpp"

namespace dwg::core::format {

[[nodiscard]] bool SummaryInfoUsesUtf16(DwgVersion version) noexcept;

struct SummaryInfoRecord {
    std::string title;
    std::string subject;
    std::string author;
    std::string keywords;
    std::string comments;
    std::string last_saved_by;
    std::string revision_number;
    std::string hyperlink_base;
    std::uint32_t revision = 0;
    std::uint32_t total_editing_time_ms = 0;
    std::uint32_t created_julian_day = 0;
    std::uint32_t created_ms = 0;
    std::uint32_t modified_julian_day = 0;
    std::uint32_t modified_ms = 0;
    std::vector<std::pair<std::string, std::string>> custom_properties;

    std::uint32_t trailer0 = 0;
    std::uint32_t trailer1 = 0;
};

[[nodiscard]] std::optional<SummaryInfoRecord> ParseSummaryInfo(
    std::span<const std::uint8_t> content, DwgVersion version);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> EncodeSummaryInfo(
    const SummaryInfoRecord& record, DwgVersion version);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> ReencodeSummaryInfo(
    std::span<const std::uint8_t> content, DwgVersion source, DwgVersion target);

}
