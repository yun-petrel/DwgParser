#include "dwg/rendering/text_advance.hpp"

#include "dwg/rendering/shx_text_shapes.hpp"

namespace dwg::rendering {

double TextAdvance::EstimateEm(const std::string& s) {

    double w = 0;
    for (const char32_t cp : ShxTextShapes::DecodeUtf8(s)) {
        if (cp >= 0x2E80) {
            w += 1.0;
        } else if (cp == '.' || cp == ',' || cp == ':' || cp == ';' || cp == '\'' ||
                   cp == ' ') {
            w += 0.278;
        } else if (cp == '-' || cp == '(' || cp == ')') {
            w += 0.333;
        } else if (cp == '/') {
            w += 0.26;
        } else if (cp == '%') {
            w += 0.889;
        } else if (cp >= '0' && cp <= '9') {
            w += 0.556;
        } else {
            w += 0.584;
        }
    }
    return w;
}

}
