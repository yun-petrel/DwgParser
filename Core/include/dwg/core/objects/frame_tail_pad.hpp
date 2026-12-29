#pragma once

#include <cstdlib>

#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

inline bool TargetPadsWithOne(DwgVersion target) {

    if (std::getenv("DWG_PAD_ZERO") != nullptr) return false;
    if (std::getenv("DWG_PAD_LEGACY") != nullptr) {
        return target == DwgVersion::kAc1015 || target == DwgVersion::kAc1021;
    }
    (void)target;
    return true;
}

inline void AlignByTargetPad(io::BitWriter& w, DwgVersion target) {
    const bool pad_one = TargetPadsWithOne(target);
    while ((w.BitPosition() & 7) != 0) w.WriteB(pad_one);
}

}
