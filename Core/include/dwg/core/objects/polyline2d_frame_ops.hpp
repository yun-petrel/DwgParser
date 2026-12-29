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

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/objects/polyline2d_geometry_codec.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

struct Polyline2dFrameRef {
    std::uint64_t handle = 0;
    std::size_t ms_start = 0;
};

enum class Polyline2dFrameKind { kOther, kHead, kVertex, kSeqend };

[[nodiscard]] Polyline2dFrameKind ClassifyPolyline2dFrame(
    std::span<const std::uint8_t> file, std::size_t ms_start, DwgVersion version,
    std::uint64_t head_handle);

struct Polyline2dVertexFrame {
    std::uint64_t handle = 0;
    std::size_t ms_start = 0;
    std::size_t frame_bytes = 0;
    Vertex2dGeometry geometry;
};

struct Polyline2dGroup {
    std::uint64_t head_handle = 0;
    std::size_t head_ms_start = 0;
    Polyline2dGeometry head_geometry;
    std::vector<Polyline2dVertexFrame> vertices;
    std::uint64_t seqend_handle = 0;
};

[[nodiscard]] bool ParsePolyline2dGroup(std::span<const std::uint8_t> file,
                                        DwgVersion version, std::uint64_t head_handle,
                                        std::span<const Polyline2dFrameRef> frames,
                                        Polyline2dGroup* out, std::string* why);

struct Polyline2dVertexEditOp {
    enum class Kind { kInsert, kRemove } kind = Kind::kInsert;
    int index = 0;
    double x = 0.0;
    double y = 0.0;
    double bulge = 0.0;
    double start_width = 0.0;
    double end_width = 0.0;
};

[[nodiscard]] bool ApplyPolyline2dVertexOps(
    const std::vector<Vertex2dGeometry>& vertices,
    const std::vector<Polyline2dVertexEditOp>& ops, std::vector<Vertex2dGeometry>* out,
    std::string* why);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> BuildVertex2dFrameFromTemplate(
    std::span<const std::uint8_t> template_frame, std::size_t template_ms_start,
    DwgVersion version, std::uint64_t new_handle, const Vertex2dGeometry& geometry,
    std::uint64_t prev_handle, std::uint64_t next_handle, std::string* why);

void SetPolyline2dClosed(Polyline2dGeometry* geometry, bool closed) noexcept;

[[nodiscard]] std::optional<std::vector<std::uint8_t>> RebuildPolyline2dHeadFrame(
    std::span<const std::uint8_t> file, std::size_t head_ms_start, DwgVersion version,
    std::uint64_t first_vertex_handle, std::uint64_t last_vertex_handle,
    std::optional<bool> closed, std::string* why);

}
