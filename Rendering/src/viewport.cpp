#include "dwg/rendering/view_transform.hpp"

#include <algorithm>

namespace dwg::rendering {

ViewTransform ViewTransform::From(const Viewport& viewport) noexcept {
    ViewTransform t;
    const auto& b = viewport.world_bounds;

    if (viewport.scale > 0.0) {
        t.scale_ = viewport.scale;
    } else if (b.IsValid() && viewport.output_width > 0.0 && viewport.output_height > 0.0) {
        const double w = b.Width();
        const double h = b.Height();

        if (w <= 0.0 || h <= 0.0) {
            t.scale_ = 1.0;
        } else {
            t.scale_ = std::min(viewport.output_width / w, viewport.output_height / h);
        }
    } else {
        t.scale_ = 1.0;
    }

    if (b.IsValid()) {
        t.offset_x_ = -b.MinX() * t.scale_;
        t.offset_y_ = b.MaxY() * t.scale_;
    }
    return t;
}

}
