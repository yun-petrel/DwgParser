#include "dwg/api/world_frame.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "dwg/api/block_expand.hpp"
#include "dwg/api/svg_export.hpp"

namespace dwg::api {
namespace {

bool IsUnboundedFrameType(const std::string& type) {
    return type == "Ray" || type == "XLine";
}

}

WorldFrame ComputeWorldFrame(const Database& db) {

    std::vector<std::uint64_t> paper_roots;
    for (const auto& b : db.BlockHeaders()) {
        if (b.name.rfind("*Paper_Space", 0) == 0) paper_roots.push_back(b.handle);
    }

    std::vector<EntityInfo> ents;
    std::vector<SvgShape> shapes;
    std::vector<EntityInfo> anchors;
    SvgRenderStats stats;
    ExpandForRender(db.Entities(), db.BlockHeaders(), ents, shapes, stats, nullptr, nullptr,
                    nullptr, &anchors, paper_roots.empty() ? nullptr : &paper_roots, true, nullptr,
                    nullptr, nullptr, nullptr);
    ents.insert(ents.end(), anchors.begin(), anchors.end());

    Bounds b{};
    for (const auto& e : ents) {
        if (e.is_erased || e.invisible) continue;
        if (IsUnboundedFrameType(e.type)) continue;
        const Bounds eb = e.Extents();
        if (!eb.valid) continue;
        if (!b.valid) {
            b = eb;
            continue;
        }
        b.min_x = std::min(b.min_x, eb.min_x);
        b.min_y = std::min(b.min_y, eb.min_y);
        b.min_z = std::min(b.min_z, eb.min_z);
        b.max_x = std::max(b.max_x, eb.max_x);
        b.max_y = std::max(b.max_y, eb.max_y);
        b.max_z = std::max(b.max_z, eb.max_z);
    }

    WorldFrame out{};
    if (!b.valid || b.Width() <= 0.0 || b.Height() <= 0.0) {

        out.min_x = -100.0;
        out.min_y = -100.0;
        out.max_x = 100.0;
        out.max_y = 100.0;
        return out;
    }

    if (b.Width() < 1e-9) {
        const double cx = (b.min_x + b.max_x) * 0.5;
        b.min_x = cx - 100.0;
        b.max_x = cx + 100.0;
    }
    if (b.Height() < 1e-9) {
        const double cy = (b.min_y + b.max_y) * 0.5;
        b.min_y = cy - 100.0;
        b.max_y = cy + 100.0;
    }

    const double mx = std::max(b.Width() * 0.02, 1e-9);
    const double my = std::max(b.Height() * 0.02, 1e-9);
    b.min_x -= mx;
    b.max_x += mx;
    b.min_y -= my;
    b.max_y += my;

    if (!std::isfinite(b.min_x) || !std::isfinite(b.min_y) || !std::isfinite(b.max_x) ||
        !std::isfinite(b.max_y) || !(b.Width() > 0.0) || !(b.Height() > 0.0)) {
        return out;
    }
    out.valid = true;
    out.min_x = b.min_x;
    out.min_y = b.min_y;
    out.max_x = b.max_x;
    out.max_y = b.max_y;
    return out;
}

}
