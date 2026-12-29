#include "dwg/api/write_export.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <string_view>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/format/class_table.hpp"
#include "dwg/core/format/container_r2000.hpp"
#include "dwg/core/format/container_r2004.hpp"
#include "dwg/core/format/container_r2007.hpp"
#include "dwg/core/format/r2000_stream_rebuild.hpp"
#include "dwg/core/format/r2000_writer.hpp"
#include "dwg/core/format/r2004_writer.hpp"
#include "dwg/core/format/r2007_writer.hpp"
#include "dwg/core/format/section_transform.hpp"
#include "dwg/core/objects/polyline2d_frame_ops.hpp"
#include "dwg/core/objects/circle_geometry_codec.hpp"
#include "dwg/core/objects/dimension_geometry_codec.hpp"
#include "dwg/core/objects/ellipse_geometry_codec.hpp"
#include "dwg/core/objects/insert_geometry_codec.hpp"
#include "dwg/core/objects/line_geometry_codec.hpp"
#include "dwg/core/objects/lw_polyline_geometry_codec.hpp"
#include "dwg/core/objects/mleader_geometry_codec.hpp"
#include "dwg/core/objects/mtext_geometry_codec.hpp"
#include "dwg/core/objects/object_stream_edit.hpp"
#include "dwg/core/objects/point_geometry_codec.hpp"
#include "dwg/core/objects/polyline2d_geometry_codec.hpp"
#include "dwg/core/objects/table_geometry_codec.hpp"
#include "dwg/core/objects/text_geometry_codec.hpp"
#include "dwg/core/objects/viewport_geometry_codec.hpp"
#include "dwg/core/objects/wipeout_geometry_codec.hpp"
#include "dwg/core/version.hpp"
#include "write_export_internal.hpp"

namespace dwg::api {

Polyline2dCascade ApplyPolyline2dVertexEdits(
    const std::vector<std::uint8_t>& source, dwg::core::DwgVersion version,
    const std::vector<EntityGeometryEdit>& edits, dwg::core::Diagnostics& diags,
    std::vector<std::uint64_t>* edited_handles, std::vector<std::uint8_t>* out_content,
    std::string* why) {
  namespace co = dwg::core::objects;
  namespace cf = dwg::core::format;
  const auto fail = [why](std::string reason) {
    if (why != nullptr) *why = std::move(reason);
    return Polyline2dCascade::kFailed;
  };

  dwg::core::Diagnostics probe_diags;
  const auto container = cf::ContainerR2000::TryParse(source, probe_diags);
  if (!container.has_value()) return Polyline2dCascade::kNotApplicable;
  std::vector<co::Polyline2dFrameRef> frames;
  std::uint64_t max_handle = 0;
  for (const auto& [handle, offset] : container->ObjectMap()) {
    frames.push_back(co::Polyline2dFrameRef{handle, offset});
    max_handle = std::max(max_handle, handle);
  }
  std::sort(frames.begin(), frames.end(),
            [](const co::Polyline2dFrameRef& a, const co::Polyline2dFrameRef& b) {
              return a.ms_start < b.ms_start;
            });
  const auto find_frame = [&](std::uint64_t handle) -> const co::Polyline2dFrameRef* {
    for (const auto& f : frames)
      if (f.handle == handle) return &f;
    return nullptr;
  };

  bool has_vertex_surgery = false;
  for (const auto& e : edits) {
    if (!e.vertex_ops.empty()) {
      has_vertex_surgery = true;
      break;
    }
  }
  if (!has_vertex_surgery) return Polyline2dCascade::kNotApplicable;

  for (const auto& e : edits) {
    const auto* frame = find_frame(e.handle);
    if (frame == nullptr) return Polyline2dCascade::kNotApplicable;
    if (co::ClassifyPolyline2dFrame(source, frame->ms_start, version, e.handle) !=
        co::Polyline2dFrameKind::kHead)
      return Polyline2dCascade::kNotApplicable;
    if (e.vertex_ops.empty() || !e.scalars.empty() || !e.strings.empty())
      return fail("POLYLINE_2D 顶点增删通道不与其它编辑混用（句柄 0x" + Hex64(e.handle) +
                  "）；请分次提交");
  }

  std::vector<cf::R2000FrameOp> frame_ops;
  std::uint64_t next_handle = max_handle + 1;
  for (const auto& e : edits) {
    co::Polyline2dGroup group;
    std::string group_why;
    if (!co::ParsePolyline2dGroup(source, version, e.handle, frames, &group, &group_why))
      return fail("POLYLINE_2D 组解析失败（句柄 0x" + Hex64(e.handle) + "）：" + group_why);
    if (group.vertices.empty())
      return fail("POLYLINE_2D（句柄 0x" + Hex64(e.handle) +
                  "）现有 0 枚顶点：空组插值需要顶点帧模板，另票支持");
    std::vector<dwg::core::objects::Vertex2dGeometry> geoms;
    for (const auto& v : group.vertices) geoms.push_back(v.geometry);
    std::vector<co::Polyline2dVertexEditOp> core_ops;
    std::optional<bool> closed_override;
    for (const auto& op : e.vertex_ops) {

      if (op.kind == VertexEditOp::Kind::kSetClosed) {
        closed_override = op.closed;
        continue;
      }
      core_ops.push_back({op.kind == VertexEditOp::Kind::kInsert
                              ? co::Polyline2dVertexEditOp::Kind::kInsert
                              : co::Polyline2dVertexEditOp::Kind::kRemove,
                          op.index, op.x, op.y, op.bulge, op.start_width, op.end_width});
    }
    std::vector<dwg::core::objects::Vertex2dGeometry> new_geoms;
    if (!core_ops.empty()) {
      if (!co::ApplyPolyline2dVertexOps(geoms, core_ops, &new_geoms, why))
        return Polyline2dCascade::kFailed;
    } else {
      new_geoms = geoms;
      const bool current_closed = (group.head_geometry.flag & 0x1) != 0;
      if (closed_override.has_value() && *closed_override == current_closed) {
        edited_handles->push_back(e.handle);
        continue;
      }
    }

    std::uint64_t first_new = 0;
    std::uint64_t last_new = 0;
    if (!core_ops.empty()) {

      for (const auto& v : group.vertices)
        frame_ops.push_back({cf::R2000FrameOp::Kind::kDelete,
                             static_cast<std::uint32_t>(v.ms_start), 0, {}});
      const auto& template_vertex = group.vertices.front();
      const auto template_span = std::span<const std::uint8_t>(source)
                                     .subspan(template_vertex.ms_start,
                                              template_vertex.frame_bytes);
      std::vector<std::uint64_t> new_handles(new_geoms.size());
      for (std::size_t i = 0; i < new_geoms.size(); ++i)
        new_handles[i] = next_handle++;
      for (std::size_t i = 0; i < new_geoms.size(); ++i) {
        const auto handle = new_handles[i];
        if (i == 0) first_new = handle;
        last_new = handle;

        const std::uint64_t prev =
            i == 0 ? group.head_handle : new_handles[i - 1];
        const std::uint64_t next =
            i + 1 < new_geoms.size() ? new_handles[i + 1] : group.seqend_handle;
        auto frame = co::BuildVertex2dFrameFromTemplate(template_span, 0, version, handle,
                                                         new_geoms[i], prev, next, why);
        if (!frame.has_value())
          return fail("顶点帧构建失败（模板 ms_start=" +
                      std::to_string(template_vertex.ms_start) + " frame_bytes=" +
                      std::to_string(template_vertex.frame_bytes) + " source=" +
                      std::to_string(source.size()) + "）：" + *why);
        frame_ops.push_back(
            {cf::R2000FrameOp::Kind::kAppend, 0, handle, std::move(*frame)});
      }
    } else {
      first_new = group.vertices.front().handle;
      last_new = group.vertices.back().handle;
    }

    auto head = co::RebuildPolyline2dHeadFrame(source, group.head_ms_start, version,
                                               first_new, last_new, closed_override, why);
    if (!head.has_value()) return Polyline2dCascade::kFailed;
    frame_ops.push_back({cf::R2000FrameOp::Kind::kReplace,
                         static_cast<std::uint32_t>(group.head_ms_start), 0,
                         std::move(*head)});
    edited_handles->push_back(e.handle);
  }

  if (frame_ops.empty()) {
    *out_content = source;
    return Polyline2dCascade::kOk;
  }
  auto content = cf::RebuildR2000FileWithFrameOps(source, frame_ops, diags);
  if (!content.has_value()) return Polyline2dCascade::kFailed;
  *out_content = std::move(*content);
  return Polyline2dCascade::kOk;
}

}
