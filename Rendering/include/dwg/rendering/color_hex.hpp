#pragma once

#include <cstdint>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>

namespace dwg::rendering {

[[nodiscard]] inline std::string ColorHex(std::uint32_t color) {
    std::ostringstream os;
    os.imbue(std::locale::classic());
    os << '#' << std::hex << std::uppercase << std::setw(6) << std::setfill('0')
       << (color & 0xFFFFFFu);
    return os.str();
}

}
