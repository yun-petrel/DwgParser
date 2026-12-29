#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/document.hpp"

namespace dwg::core::objects {

struct EedAuditResult {
    int sliced = 0;
    int chunks = 0;
    int unregistered = 0;
    int abandon = 0;
    int col_mtext = 0;
    int col_chunks = 0;
    int bb01 = 0;
    int bb00 = 0;
    int bb_signed_trap = 0;

    std::vector<std::string> col_handles;

    std::vector<std::string> abandon_lines;
};

[[nodiscard]] EedAuditResult EedAuditOf(std::span<const std::uint8_t> data,
                                        const Document& doc);

}
