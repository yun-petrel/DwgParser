#pragma once

#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core {

struct ConvertStats {

    int frames_total = 0;
    int frames_reencoded = 0;
    int frames_carried = 0;
    int frames_rejected = 0;
    int cross_family_carried = 0;
    std::map<std::int16_t, int> cross_family_by_type;
    int prune = 0;
    int prune_appid = 0;
    int prune_xrecord = 0;
    int prune_dict = 0;

    int sections_reencoded = 0;
    int sections_carried = 0;
    int sections_dropped = 0;
    std::vector<std::string> notes;
};

[[nodiscard]] bool TryConvertVersion(std::span<const std::uint8_t> source, DwgVersion target,
                                     std::vector<std::uint8_t>* out, Diagnostics& diags,
                                     ConvertStats* stats = nullptr);

}
