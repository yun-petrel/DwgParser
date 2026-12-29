#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/io/bit_writer.hpp"

namespace dwg::core::objects {

std::vector<std::uint8_t> EncodeCodepageBytes(const std::string& value,
                                              Diagnostics* diags = nullptr);

void WriteTvCodepage(io::BitWriter& w, const std::string& value, bool trailing_nul,
                     Diagnostics* diags = nullptr);

}
