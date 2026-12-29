#include "dim_block_text.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace dwg::api {
namespace {

constexpr std::int16_t kAng3ptSubtype = 4;
constexpr std::int16_t kAng2lnSubtype = 5;

const EntityInfo* FirstMTextInEntities(std::span<const EntityInfo> entities,
                                       const std::vector<std::uint64_t>* owned,
                                       std::uint64_t owner_handle) {
    for (const auto& m : entities) {
        if (m.type != "MText") continue;
        bool hit = m.owner_handle == owner_handle;
        if (!hit && owned != nullptr) {
            for (const auto h : *owned) {
                if (h != 0 && h == m.handle) {
                    hit = true;
                    break;
                }
            }
        }
        if (hit) return &m;
    }
    return nullptr;
}

const EntityInfo* FirstSolidInEntities(std::span<const EntityInfo> entities,
                                      const std::vector<std::uint64_t>* owned,
                                      std::uint64_t owner_handle) {
    for (const auto& m : entities) {
        if (m.type != "Solid") continue;
        bool hit = m.owner_handle == owner_handle;
        if (!hit && owned != nullptr) {
            for (const auto h : *owned) {
                if (h != 0 && h == m.handle) {
                    hit = true;
                    break;
                }
            }
        }
        if (hit) return &m;
    }
    return nullptr;
}

const EntityInfo* FindDimBlockSolid(std::uint64_t dim_block_handle,
                                    std::span<const EntityInfo> entities,
                                    std::span<const BlockHeaderInfo> blocks) {
    if (dim_block_handle == 0) return nullptr;
    for (const auto& b : blocks) {
        if (b.handle != dim_block_handle) continue;
        if (b.owned_resolved && !b.owned.empty()) {
            if (const auto* s = FirstSolidInEntities(entities, &b.owned, dim_block_handle))
                return s;
        }
        break;
    }
    return FirstSolidInEntities(entities, nullptr, dim_block_handle);
}

}

const EntityInfo* FindDimBlockText(std::uint64_t dim_block_handle,
                                   std::span<const EntityInfo> entities,
                                   std::span<const BlockHeaderInfo> blocks) {
    if (dim_block_handle == 0) return nullptr;

    for (const auto& b : blocks) {
        if (b.handle != dim_block_handle) continue;
        if (b.owned_resolved && !b.owned.empty()) {
            if (const auto* m = FirstMTextInEntities(entities, &b.owned, dim_block_handle))
                return m;
        }
        break;
    }

    return FirstMTextInEntities(entities, nullptr, dim_block_handle);
}

void ApplyDimBlockText(EntityInfo& dim, const EntityInfo& mtext, bool display_text_only) {

    if (!mtext.text.empty()) {
        dim.text = mtext.text;
        if (!display_text_only) dim.dim_user_text = mtext.text;
    }
    if (display_text_only) return;

    dim.center = mtext.center;
    if (mtext.height > 0.0) dim.dim_text_height = mtext.height;
    dim.rotation = mtext.rotation;

    dim.style_font_file = mtext.style_font_file;
    dim.style_bigfont_file = mtext.style_bigfont_file;
    dim.text_h_align = mtext.text_h_align;
    dim.text_v_align = mtext.text_v_align;
}

std::vector<EntityInfo> WithDimBlockTexts(std::span<const EntityInfo> entities,
                                          std::span<const BlockHeaderInfo> blocks) {
    bool any = false;
    for (const auto& e : entities) {
        if (e.dim_block_handle != 0) {
            any = true;
            break;
        }
    }
    if (!any) return {};
    std::vector<EntityInfo> out(entities.begin(), entities.end());
    for (auto& e : out) {
        if (e.dim_block_handle == 0) continue;
        if (const auto* m = FindDimBlockText(e.dim_block_handle, out, blocks))
            ApplyDimBlockText(e, *m);

        if (const auto* s = FindDimBlockSolid(e.dim_block_handle, out, blocks);
            s != nullptr && s->corners.size() >= 3) {
            double max_d = 0.0;
            for (std::size_t i = 0; i < s->corners.size(); ++i) {
                for (std::size_t j = i + 1; j < s->corners.size(); ++j) {
                    const double dx = s->corners[i].x - s->corners[j].x;
                    const double dy = s->corners[i].y - s->corners[j].y;
                    max_d = std::max(max_d, std::hypot(dx, dy));
                }
            }
            if (max_d > 1e-9) e.dim_asz = max_d;
        }
    }
    return out;
}

void FillAngularDimBlockTexts(std::span<EntityInfo> entities,
                              std::span<const BlockHeaderInfo> blocks) {
    for (auto& e : entities) {
        if (e.dim_block_handle == 0) continue;

        if (e.dim_subtype != kAng3ptSubtype && e.dim_subtype != kAng2lnSubtype) continue;
        if (const auto* m = FindDimBlockText(e.dim_block_handle, entities, blocks))
            ApplyDimBlockText(e, *m, true);
    }
}

}
