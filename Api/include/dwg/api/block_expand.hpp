// DwgParser - Copyright (C) 2026 yun-petrel
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as published
// by the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.
//
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <optional>
#include <span>
#include <unordered_set>
#include <vector>

#include "dwg/api/database.hpp"
#include "dwg/api/svg_export.hpp"

namespace dwg::api {

struct LayerRenderPlan {
    std::unordered_set<std::uint64_t> hidden_layer_handles;

    std::unordered_set<std::uint64_t> frozen_layer_handles;
    bool split_off_frozen = false;

    [[nodiscard]] bool IsVisible(std::uint64_t layer_handle) const {
        return hidden_layer_handles.find(layer_handle) == hidden_layer_handles.end();
    }

    [[nodiscard]] bool IsFrozen(std::uint64_t layer_handle) const {
        return frozen_layer_handles.find(layer_handle) != frozen_layer_handles.end();
    }

    [[nodiscard]] bool Empty() const noexcept {
        return hidden_layer_handles.empty() && frozen_layer_handles.empty();
    }
};

struct BlockXform {
    double a = 1.0;
    double b = 0.0;
    double c = 0.0;
    double d = 1.0;
    double tx = 0.0;
    double ty = 0.0;

    [[nodiscard]] Point Apply(Point p) const noexcept {
        return Point{a * p.x + c * p.y + tx, b * p.x + d * p.y + ty, p.z};
    }

    [[nodiscard]] Point ApplyLinear(Point v) const noexcept {
        return Point{a * v.x + c * v.y, b * v.x + d * v.y, v.z};
    }

    [[nodiscard]] BlockXform Compose(const BlockXform& inner) const noexcept {
        BlockXform r;
        r.a = a * inner.a + c * inner.b;
        r.b = b * inner.a + d * inner.b;
        r.c = a * inner.c + c * inner.d;
        r.d = b * inner.c + d * inner.d;
        r.tx = a * inner.tx + c * inner.ty + tx;
        r.ty = b * inner.tx + d * inner.ty + ty;
        return r;
    }

    [[nodiscard]] double Det() const noexcept { return a * d - b * c; }

    [[nodiscard]] double AvgScale() const noexcept;

    [[nodiscard]] std::optional<BlockXform> Inverse() const noexcept;

    [[nodiscard]] bool IsIdentity() const noexcept {
        return a == 1.0 && b == 0.0 && c == 0.0 && d == 1.0 && tx == 0.0 && ty == 0.0;
    }
};

[[nodiscard]] BlockXform MakeInsertXform(const EntityInfo& ins, const BlockHeaderInfo& header);

[[nodiscard]] EntityInfo TransformInfo(const EntityInfo& e, const BlockXform& xf);

struct WorldXformLedger {
    std::vector<BlockXform> entities;
    std::vector<BlockXform> anchors;
};

void ExpandForRender(std::span<const EntityInfo> entities,
                     std::span<const BlockHeaderInfo> blocks,
                     std::vector<EntityInfo>& out_entities,
                     std::vector<SvgShape>& out_shapes,
                     SvgRenderStats& stats,
                     const std::vector<std::string>* only_layers = nullptr,
                     const std::vector<int>* only_colors = nullptr,
                     const std::vector<std::string>* hidden_layers = nullptr,
                     std::vector<EntityInfo>* insert_anchors = nullptr,
                     const std::vector<std::uint64_t>* owner_roots = nullptr,
                     bool owner_roots_exclude = false,
                     const LayerRenderPlan* layer_plan = nullptr,
                     WorldXformLedger* world_ledger = nullptr,
                     const std::vector<std::uint64_t>* hidden_handles = nullptr,
                     const std::vector<std::uint64_t>* draw_order = nullptr);

}
