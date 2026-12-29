#include "dwg/rendering/shx_shape.hpp"

#include <cmath>
#include <cstddef>

#include "dwg/rendering/shx_font.hpp"

namespace dwg::rendering {

std::vector<std::vector<dwg::core::Vec2>> ShxShapeShapes::Strokes(
    const ShxFont& font, int shape_id, double size, double rotation,
    double width_factor, double oblique) {
    std::vector<std::vector<dwg::core::Vec2>> out;
    if (!(size > 0.0) || !std::isfinite(size)) return out;
    if (shape_id <= 0 || !font.HasGlyph(shape_id)) return out;

    const auto glyph = font.DecodeChar(static_cast<char32_t>(shape_id));
    if (glyph == nullptr) return out;

    const double wf =
        (std::isfinite(width_factor) && width_factor != 0.0) ? width_factor : 1.0;
    const double shear = std::isfinite(oblique) ? std::tan(oblique) : 0.0;
    const double c = std::cos(rotation), s = std::sin(rotation);

    out.reserve(glyph->strokes.size());
    for (const auto& flat : glyph->strokes) {
        if (flat.size() < 4) continue;
        std::vector<dwg::core::Vec2> pts;
        pts.reserve(flat.size() / 2);
        for (std::size_t i = 0; i + 1 < flat.size(); i += 2) {
            const double y = flat[i + 1] * size;
            const double x = (flat[i] * wf + flat[i + 1] * shear) * size;
            pts.push_back(dwg::core::Vec2{x * c - y * s, x * s + y * c});
        }
        out.push_back(std::move(pts));
    }
    return out;
}

}
