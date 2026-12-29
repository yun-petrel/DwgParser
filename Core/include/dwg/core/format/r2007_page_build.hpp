#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/compression/crc_random_encoder.hpp"

namespace dwg::core::format::detail {

using Rng = compression::CrcRandomEncoder;

struct R2007SectionInput {
    std::string name;
    std::vector<std::uint8_t> content;
    std::int64_t data_size = 0;
    std::int64_t max_size = 0;
    std::int64_t encrypted = 0;
    std::int64_t hashcode = 0;
    std::int64_t unknown = 0;
    std::int64_t encoded = 0;
};

struct R2007PagePlan {
    std::int64_t number = 0;
    std::uint64_t offset = 0;
    std::uint64_t comp_size = 0;
    std::uint64_t uncomp_size = 0;
    std::uint32_t checksum = 0;
    std::uint64_t crc = 0;
    std::vector<std::uint8_t> disk;
    std::uint64_t address = 0;
};

struct R2007SectionPlan {
    R2007SectionInput input;
    std::vector<R2007PagePlan> pages;
};

struct R2007SystemPagePlan {
    std::vector<std::uint8_t> page;
    std::uint64_t page_size = 0;
    std::uint64_t comp = 0;
    std::uint64_t uncomp = 0;
    std::int64_t correction = 0;
    std::uint64_t crc_comp = 0;
    std::uint64_t crc_uncomp = 0;
    std::uint64_t address1 = 0;
    std::uint64_t address2 = 0;
};

[[nodiscard]] std::uint64_t Align8(std::uint64_t v) noexcept;
[[nodiscard]] std::uint64_t Align32(std::uint64_t v) noexcept;

[[nodiscard]] std::uint64_t SystemPageSize(std::uint64_t uncomp_len) noexcept;

[[nodiscard]] std::uint64_t DefaultPageCapacity() noexcept;

[[nodiscard]] R2007PagePlan BuildDataPage(std::span<const std::uint8_t> uncomp, std::int64_t id,
                                          std::uint64_t offset, bool rs_encoded,
                                          Rng& rng);

[[nodiscard]] R2007SystemPagePlan BuildSystemPage(std::span<const std::uint8_t> uncomp,
                                                  Rng& rng);

}
