#pragma once

#include <cctype>
#include <string>
#include <string_view>

namespace dwg::core::format {

struct ComplexProxyClass {
    bool refuse = false;
    std::string display;
};

inline ComplexProxyClass ClassifyComplexProxyClass(std::string_view dxf_name, int type_code) {
    std::string up;
    up.reserve(dxf_name.size());
    for (char c : dxf_name) {
        up.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    }
    if (up == "ARCALIGNEDTEXT" || up == "TCH_DBCONFIG" || up == "SUN") {
        return {true, up};
    }
    if (up.empty()) {
        if (type_code == 551 || type_code == 552) {
            return {true, "类名未解析，按原号码判"};
        }
        return {false, {}};
    }
    return {false, up};
}

}
