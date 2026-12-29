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

#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "dwg/api/database.hpp"

namespace dwg::api {

struct SvgRenderStats {
    std::size_t entities_seen = 0;
    std::size_t entities_drawn = 0;
    std::size_t entities_skipped = 0;

    std::size_t entities_hidden_layer = 0;
    std::size_t placeholder_entities = 0;
    std::size_t elements = 0;

    std::size_t hatch_pattern_segments = 0;

    std::size_t entities_colored = 0;
    double scale = 1000.0;
    double margin = 10.0;

    bool blue_frame_used = false;

    std::map<std::string, std::size_t> skipped_by_type;

    std::size_t expanded_inserts = 0;
    std::size_t unresolved_inserts = 0;
    std::size_t insert_cycles = 0;
    std::size_t expanded_entities = 0;
};

enum class SvgShape {
    kLine, kCircle, kArc, kPoint, kPolyline, kPolygon, kText, kRect,
    kTable,
    kInsertMarker,
    kDimension,
    kTolerance,
    kEllipse,
    kHatch,
    kMLeader,
    kShape,
    kSkip,
};

[[nodiscard]] SvgShape SvgShapeOf(const EntityInfo& entity) noexcept;

[[nodiscard]] std::string RenderSvgFromEntities(std::span<const EntityInfo> entities,
                                                SvgRenderStats* stats = nullptr,
                                                bool dark = false);

[[nodiscard]] std::string RenderSvgFromEntities(std::span<const EntityInfo> entities,
                                                std::span<const BlockHeaderInfo> blocks,
                                                SvgRenderStats* stats = nullptr,
                                                bool dark = false, int pdmode = 0);

[[nodiscard]] std::string RenderSvg(const Database& db, SvgRenderStats* stats = nullptr,
                                    bool dark = false);

[[nodiscard]] std::string RenderSvgLayoutPage(const Database& db, SvgRenderStats* stats = nullptr,
                                              bool dark = false);

[[nodiscard]] std::string RenderSvgLayoutPage(std::span<const EntityInfo> entities,
                                              std::span<const BlockHeaderInfo> blocks,
                                              SvgRenderStats* stats = nullptr, bool dark = false);

[[nodiscard]] bool WriteSvgFile(const Database& db, const std::string& path,
                                SvgRenderStats* stats = nullptr, bool dark = false);

struct PngLayerFilter {
    std::vector<std::string> layers;
    std::vector<int> colors;

    std::vector<std::string> hidden_layers;

    std::vector<std::uint64_t> hidden_handles;

    std::vector<std::uint64_t> draw_order;

    enum class OwnerRootMode { kAll, kInclude, kExclude };
    OwnerRootMode owner_mode = OwnerRootMode::kAll;

    std::vector<std::uint64_t> owner_roots;
};

[[nodiscard]] bool WriteSvgLayeredFile(const Database& db, const std::string& path,
                                       const PngLayerFilter& filter,
                                       SvgRenderStats* stats = nullptr, bool dark = false);

[[nodiscard]] std::string FormatTypeDistribution(const Database& db);

[[nodiscard]] std::string FormatParseRate(std::size_t seen, std::size_t decoded,
                                          std::size_t non_entity, std::size_t rejected,
                                          std::size_t dropped);

[[nodiscard]] std::string_view TypeNameOf(std::int16_t type_code) noexcept;

}
