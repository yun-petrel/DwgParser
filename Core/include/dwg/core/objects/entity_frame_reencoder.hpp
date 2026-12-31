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
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::format {
class ClassTable;
struct TargetShape;
}

namespace dwg::core::objects {

struct LineGeometry;
struct CircleGeometry;
struct ArcGeometry;
struct EllipseGeometry;
struct PointGeometry;
struct LwPolylineGeometry;
struct Polyline2dGeometry;
struct Polyline3dGeometry;
struct Vertex2dGeometry;
struct InsertGeometry;
struct TextGeometry;
struct AttribTailGeometry;
struct MTextGeometry;
struct WipeoutGeometry;
struct MLeaderGeometry;
struct TableGeometryValue;
struct DimensionGeometry;
struct ViewportGeometry;
struct SolidGeometry;

struct ModelerGeometryGeometry {
    double px = 0.0, py = 0.0, pz = 0.0;
    double src_point[3] = {0.0, 0.0, 0.0};
    std::int64_t comp_start[3] = {-1, -1, -1};
    int comp_bits[3] = {0, 0, 0};
    std::int64_t geom_start = -1;
    std::int64_t comp0_start = -1;
    std::int64_t comp2_end = -1;
    std::int64_t geom_end = -1;
    std::int64_t hs = -1;
};

struct GeometryEditView {
    LineGeometry* line = nullptr;
    CircleGeometry* circle = nullptr;
    ArcGeometry* arc = nullptr;
    EllipseGeometry* ellipse = nullptr;
    PointGeometry* point = nullptr;
    LwPolylineGeometry* lw_polyline = nullptr;
    Polyline2dGeometry* polyline2d = nullptr;
    Polyline3dGeometry* polyline3d = nullptr;
    Vertex2dGeometry* vertex2d = nullptr;
    InsertGeometry* insert = nullptr;
    TextGeometry* text = nullptr;

    AttribTailGeometry* attrib_tail = nullptr;
    MTextGeometry* mtext = nullptr;
    WipeoutGeometry* wipeout = nullptr;
    MLeaderGeometry* mleader = nullptr;
    TableGeometryValue* table = nullptr;

    SolidGeometry* solid = nullptr;

    DimensionGeometry* dimension = nullptr;

    ViewportGeometry* viewport = nullptr;

    ModelerGeometryGeometry* modeler_geometry = nullptr;
};

enum class GeometryEditStatus { kNone, kApplied, kRejected };

using GeometryMutator =
    std::function<GeometryEditStatus(std::int16_t type_code, const GeometryEditView& view,
                                     std::string* reject_reason)>;

using GeometryEditMap = std::map<std::uint64_t, GeometryMutator>;

struct EntityChainStamp {
    bool no_links = true;
    io::HandleReference prev{4, 0};
    io::HandleReference next{4, 0};
};

using EntityChainStampMap = std::map<std::uint64_t, EntityChainStamp>;

struct ViewportVxStamp {
    std::uint64_t record_handle = 0;
    bool paper_space = false;
    std::uint64_t layer_zero_handle = 0;

    std::uint64_t prev = 0;
    std::uint64_t next = 0;
};
using ViewportVxStampMap = std::map<std::uint64_t, ViewportVxStamp>;

struct ReencodedFrame {
    std::vector<std::uint8_t> bytes;
    bool geometry_reencoded = false;
    bool edited = false;

    bool resized = false;
    std::uint64_t handle = 0;

    bool in_scope = false;
    std::int16_t type_code = 0;
};

std::optional<ReencodedFrame> ReencodeEntityFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    Diagnostics& diags, const GeometryEditMap* edits = nullptr,
    const dwg::core::format::ClassTable* classes = nullptr, bool allow_resize = false,
    const dwg::core::format::TargetShape* dst = nullptr);

[[nodiscard]] std::optional<ReencodedFrame> ReencodeEntityFrameTo(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion source_version,
    DwgVersion target_version, Diagnostics& diags, const GeometryEditMap* edits = nullptr,
    const dwg::core::format::ClassTable* classes = nullptr, std::uint16_t legacy_codepage = 0,
    const std::map<std::uint64_t, std::vector<std::uint8_t>>* acis_payloads = nullptr,
    const EntityChainStampMap* chain_stamps = nullptr,
    const ViewportVxStampMap* vx_stamps = nullptr);

enum class EntityFrameReencodeStatus {
    kReencoded,
    kOutOfScope,
    kRefused,
};

struct EntityFrameReencodeResult {
    EntityFrameReencodeStatus status = EntityFrameReencodeStatus::kOutOfScope;
    ReencodedFrame frame;
    std::string why;
};

[[nodiscard]] EntityFrameReencodeResult ReencodeEntityFrameToChecked(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion source_version,
    DwgVersion target_version, Diagnostics& diags, const GeometryEditMap* edits = nullptr,
    const dwg::core::format::ClassTable* classes = nullptr, std::uint16_t legacy_codepage = 0,
    const std::map<std::uint64_t, std::vector<std::uint8_t>>* acis_payloads = nullptr,
    const EntityChainStampMap* chain_stamps = nullptr,
    const ViewportVxStampMap* vx_stamps = nullptr);

}
