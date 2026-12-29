#include "dwg/core/objects/polyline2d_frame_ops.hpp"

#include <algorithm>
#include <cmath>

#include "dwg/core/objects/entity_common_section.hpp"
#include "dwg/core/objects/handle_stream_writer.hpp"
#include "dwg/core/format/target_shape.hpp"
#include "reader/entity_reader_families.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"

namespace dwg::core::objects {
namespace {

using io::BitReader;
using io::BitWriter;

[[nodiscard]] bool TrySkipMsField(std::span<const std::uint8_t> file, std::size_t ms_start,
                                  std::size_t* type_byte_start, std::uint32_t* ms_value) {
    std::uint32_t result = 0;
    std::size_t p = ms_start;
    for (int shift = 0; shift <= 15; shift += 15) {
        if (p + 2 > file.size()) return false;
        const std::uint16_t w = static_cast<std::uint16_t>(file[p] | (file[p + 1] << 8));
        p += 2;
        if ((w & 0x8000) == 0) {
            result |= static_cast<std::uint32_t>(w) << shift;
            *ms_value = result;
            *type_byte_start = p;
            return true;
        }
        result |= static_cast<std::uint32_t>(w & 0x7FFF) << shift;
    }
    *ms_value = result;
    *type_byte_start = p;
    return true;
}

[[nodiscard]] std::optional<std::int16_t> FrameTypeCodeAt(
    std::span<const std::uint8_t> file, std::size_t ms_start) {
    std::size_t type_byte_start = 0;
    std::uint32_t ms_value = 0;
    if (!TrySkipMsField(file, ms_start, &type_byte_start, &ms_value)) return std::nullopt;
    try {
        BitReader br(file);
        br.SeekBits(static_cast<std::int64_t>(type_byte_start) * 8);
        return br.ReadBS();
    } catch (const io::BitStreamError&) {
        return std::nullopt;
    }
}

[[nodiscard]] std::optional<std::size_t> FrameByteLength(
    std::span<const std::uint8_t> file, std::size_t ms_start) {
    std::size_t type_byte_start = 0;
    std::uint32_t ms_value = 0;
    if (!TrySkipMsField(file, ms_start, &type_byte_start, &ms_value)) return std::nullopt;
    const std::size_t consumed = type_byte_start - ms_start;
    if (ms_value == 0 || ms_start + consumed + ms_value + 2 > file.size()) return std::nullopt;
    return consumed + ms_value + 2;
}

}

Polyline2dFrameKind ClassifyPolyline2dFrame(std::span<const std::uint8_t> file,
                                            std::size_t ms_start, DwgVersion version,
                                            std::uint64_t head_handle) {
    const auto type = FrameTypeCodeAt(file, ms_start);
    if (!type.has_value()) return Polyline2dFrameKind::kOther;
    if (*type == 0x0F) return Polyline2dFrameKind::kHead;
    if (*type != 0x0A && *type != 0x06) return Polyline2dFrameKind::kOther;
    EntityCommonSection sec;
    std::string parse_why;
    if (!TryParseEntityCommonSection(file, ms_start, version, &sec, &parse_why))
        return Polyline2dFrameKind::kOther;
    const std::int64_t hs = EntityHandleStreamStartBit(file, ms_start, sec, version);
    if (families::ReadEntityOwnerHandle(file, hs, version, sec.common, sec.own.value) != head_handle)
        return Polyline2dFrameKind::kOther;
    return *type == 0x0A ? Polyline2dFrameKind::kVertex : Polyline2dFrameKind::kSeqend;
}

bool ParsePolyline2dGroup(std::span<const std::uint8_t> file, DwgVersion version,
                          std::uint64_t head_handle,
                          std::span<const Polyline2dFrameRef> frames, Polyline2dGroup* out,
                          std::string* why) {
    const auto fail = [why](std::string reason) {
        if (why != nullptr) *why = std::move(reason);
        return false;
    };
    if (out == nullptr) return fail("输出为空");
    *out = Polyline2dGroup{};
    out->head_handle = head_handle;

    bool head_found = false;
    for (const auto& frame : frames) {
        const auto kind = ClassifyPolyline2dFrame(file, frame.ms_start, version, head_handle);
        if (kind == Polyline2dFrameKind::kHead) {
            EntityCommonSection sec;
            std::string parse_why;
            if (!TryParseEntityCommonSection(file, frame.ms_start, version, &sec,
                                             &parse_why))
                return fail("POLYLINE_2D 头帧公共段解不动：" + parse_why);
            BitReader br(file);
            br.SeekBits(sec.common_end_bit);
            if (!TryParsePolyline2dGeometry(br, version, &out->head_geometry))
                return fail("POLYLINE_2D 头帧几何区解不动");
            out->head_ms_start = frame.ms_start;
            head_found = true;
        } else if (kind == Polyline2dFrameKind::kVertex) {
            EntityCommonSection sec;
            std::string parse_why;
            if (!TryParseEntityCommonSection(file, frame.ms_start, version, &sec,
                                             &parse_why))
                return fail("VERTEX_2D 帧公共段解不动：" + parse_why);
            BitReader br(file);
            br.SeekBits(sec.common_end_bit);
            Polyline2dVertexFrame vf;
            vf.handle = frame.handle;
            vf.ms_start = frame.ms_start;
            vf.frame_bytes = FrameByteLength(file, frame.ms_start).value_or(0);
            if (vf.frame_bytes == 0) return fail("VERTEX_2D 帧（0x" + std::to_string(frame.handle) + "）帧长解不动");
            if (!TryParseVertex2dGeometry(br, &vf.geometry))
                return fail("VERTEX_2D 帧（0x" + std::to_string(frame.handle) +
                            "）几何区解不动");
            out->vertices.push_back(std::move(vf));
        } else if (kind == Polyline2dFrameKind::kSeqend) {
            out->seqend_handle = frame.handle;
        }
    }
    if (!head_found) return fail("句柄 0x" + std::to_string(head_handle) + " 不是 POLYLINE_2D 帧");
    return true;
}

bool ApplyPolyline2dVertexOps(const std::vector<Vertex2dGeometry>& vertices,
                              const std::vector<Polyline2dVertexEditOp>& ops,
                              std::vector<Vertex2dGeometry>* out, std::string* why) {
    const auto fail = [why](std::string reason) {
        if (why != nullptr) *why = std::move(reason);
        return false;
    };
    std::vector<Vertex2dGeometry> list = vertices;
    for (const auto& op : ops) {
        if (op.kind == Polyline2dVertexEditOp::Kind::kInsert) {
            if (op.start_width < 0.0 || op.end_width < 0.0)
                return fail("插入点宽度为负（起 " + std::to_string(op.start_width) + " / 终 " +
                            std::to_string(op.end_width) + "）");
            const auto at = static_cast<std::size_t>(
                op.index < 0 ? 0 : std::min<std::size_t>(static_cast<std::size_t>(op.index),
                                                         list.size()));
            Vertex2dGeometry g;
            g.position = Vec3{op.x, op.y, 0.0};
            g.bulge = op.bulge;

            if (op.start_width != 0.0 || op.end_width != 0.0) {
                g.start_width = op.start_width;
                g.end_width = op.end_width;
            } else {
                g.start_width = 0.0;
                g.end_width = -1.0;
            }
            list.insert(list.begin() + static_cast<std::ptrdiff_t>(at), g);
        } else {
            if (op.index < 0 || static_cast<std::size_t>(op.index) >= list.size())
                return fail("删除序号越界（" + std::to_string(op.index) + "，顶点数 " +
                            std::to_string(list.size()) + "）");
            list.erase(list.begin() + static_cast<std::ptrdiff_t>(op.index));
        }
    }
    if (list.size() < 2)
        return fail("删后剩余顶点 " + std::to_string(list.size()) +
                    " 枚 < 2（多段线无点即无几何，宁拒不写）");
    *out = std::move(list);
    return true;
}

void SetPolyline2dClosed(Polyline2dGeometry* geometry, bool closed) noexcept {
    if (geometry == nullptr) return;
    if (closed) {
        geometry->flag = static_cast<std::int16_t>(geometry->flag | 0x1);
    } else {
        geometry->flag = static_cast<std::int16_t>(geometry->flag & ~0x1);
    }
}

std::optional<std::vector<std::uint8_t>> BuildVertex2dFrameFromTemplate(
    std::span<const std::uint8_t> template_frame, std::size_t template_ms_start,
    DwgVersion version, std::uint64_t new_handle, const Vertex2dGeometry& geometry,
    std::uint64_t prev_handle, std::uint64_t next_handle, std::string* why) {
    const auto fail = [why](std::string reason) {
        if (why != nullptr) *why = std::move(reason);
        return std::nullopt;
    };
    EntityCommonSection sec;
    std::string parse_why;
    if (!TryParseEntityCommonSection(template_frame, template_ms_start, version, &sec,
                                     &parse_why))
        return fail("模板顶点帧公共段解不动：" + parse_why);

    EntityHandleStream hs;
    if (!TryParseEntityHandleStream(template_frame, template_ms_start, sec, version, &hs,
                                    &parse_why))
        return fail("模板顶点帧句柄流解不动：" + parse_why);
    if (!hs.has_links_slots) return fail("模板顶点帧没有 prev/next 链槽");

    const auto absolutize = [own = sec.own.value](io::HandleReference& ref, int abs_code) {
        if (ref.code == 6 || ref.code == 8 || ref.code == 10 || ref.code == 12 ||
            ref.code == 14) {
            ref.value = ref.Resolve(own);
            ref.code = abs_code;
        }
    };
    absolutize(hs.owner, 4);
    for (auto& reactor : hs.reactors) absolutize(reactor, 4);
    absolutize(hs.xdic, 3);
    absolutize(hs.layer, 5);
    absolutize(hs.ltype, 5);
    hs.prev.value = prev_handle;

    if (prev_handle != 0 && prev_handle + 1 == new_handle) {
        hs.prev.code = 8;
        hs.prev.value = 1;
    } else {
        hs.prev.code = 2;
    }
    hs.next.value = next_handle;
    if (next_handle == new_handle + 1) {
        hs.next.code = 6;
        hs.next.value = 0;
    } else {
        hs.next.code = 2;
    }
    io::BitWriter handles;
    if (!TryWriteEntityHandleStream(handles, hs, sec.common, version, 0x0A,
                                    format::TargetShape::ForVersion(version), &parse_why))
        return fail("模板顶点帧句柄流重发失败：" + parse_why);
    const std::int64_t handle_bits = handles.BitPosition();
    const auto handle_bytes = handles.Take();

    EntityCommonSection patched = sec;
    patched.own.value = new_handle;
    io::BitWriter body;
    WriteEntityCommonSection(body, template_frame, patched, version);
    WriteVertex2dGeometry(body, geometry);
    const std::int64_t body_bits = body.BitPosition();
    const auto body_bytes = body.Take();

    io::BitWriter type_w;
    type_w.WriteBS(0x0A);
    const std::int64_t type_bits = type_w.BitPosition();
    const auto type_bytes = type_w.Take();

    io::BitWriter main;
    main.AlignByte();
    const std::size_t ms_start = main.BytePosition();
    const std::int64_t total_bits = type_bits + 32 + body_bits + handle_bits;
    const std::uint32_t size = static_cast<std::uint32_t>((total_bits + 7) / 8);
    main.WriteMS(size);
    main.CopyBitsFrom(type_bytes, 0, type_bits);
    main.WriteRL(static_cast<std::uint32_t>(type_bits + 32 + body_bits));
    main.CopyBitsFrom(body_bytes, 0, body_bits);
    main.CopyBitsFrom(handle_bytes, 0, handle_bits);
    main.AlignByte();
    main.WriteCrc16DwgFrom(ms_start);
    return main.Take();
}

std::optional<std::vector<std::uint8_t>> RebuildPolyline2dHeadFrame(
    std::span<const std::uint8_t> file, std::size_t head_ms_start, DwgVersion version,
    std::uint64_t first_vertex_handle, std::uint64_t last_vertex_handle,
    std::optional<bool> closed, std::string* why) {
    const auto fail = [why](std::string reason) {
        if (why != nullptr) *why = std::move(reason);
        return std::nullopt;
    };
    EntityCommonSection sec;
    std::string parse_why;
    if (!TryParseEntityCommonSection(file, head_ms_start, version, &sec, &parse_why))
        return fail("POLYLINE_2D 头帧公共段解不动：" + parse_why);
    const std::int64_t hs_start =
        EntityHandleStreamStartBit(file, head_ms_start, sec, version);
    if (hs_start <= 0) return fail("POLYLINE_2D 头帧句柄流起点不可定位");

    EntityHandleStream hs;
    if (!TryParseEntityHandleStream(file, head_ms_start, sec, version, &hs, &parse_why))
        return fail("POLYLINE_2D 头帧句柄流解不动：" + parse_why);
    if (!hs.has_links_slots) return fail("POLYLINE_2D 头帧没有 prev/next 链槽");
    if (hs.type_axis.size() < 2) return fail("POLYLINE_2D 头帧类型轴不足 first/last 两槽");

    hs.type_axis[0].value = first_vertex_handle;
    hs.type_axis[0].code = 4;
    hs.type_axis[1].value = last_vertex_handle;
    hs.type_axis[1].code = 4;
    io::BitWriter handles;
    if (!TryWriteEntityHandleStream(handles, hs, sec.common, version, 0x0F,
                                    format::TargetShape::ForVersion(version), &parse_why))
        return fail("POLYLINE_2D 头帧句柄流重发失败：" + parse_why);
    const std::int64_t handle_bits = handles.BitPosition();
    const auto handle_bytes = handles.Take();

    const std::int64_t type_start_abs =
        static_cast<std::int64_t>(head_ms_start + sec.ms_consumed) * 8;
    std::int64_t type_bits = 0;
    try {
        io::BitReader type_br(file);
        type_br.SeekBits(type_start_abs);
        (void)type_br.ReadBS();
        type_bits = type_br.BitPosition() - type_start_abs;
    } catch (const io::BitStreamError&) {
        return fail("POLYLINE_2D 头帧类型码越界");
    }
    if (type_bits <= 0) return fail("POLYLINE_2D 头帧类型码位宽为空");

    io::BitWriter body;
    WriteEntityCommonSection(body, file, sec, version);
    if (closed.has_value()) {

        io::BitReader geom_br(file);
        geom_br.SeekBits(sec.common_end_bit);
        Polyline2dGeometry geom;
        if (!TryParsePolyline2dGeometry(geom_br, version, &geom))
            return fail("POLYLINE_2D 头帧几何区解不动（闭合位重发）");
        SetPolyline2dClosed(&geom, *closed);
        WritePolyline2dGeometry(body, version, geom);
    } else {
        const std::int64_t geom_bits = hs_start - sec.common_end_bit;
        if (geom_bits < 0) return fail("POLYLINE_2D 头帧几何区位窗为负");
        body.CopyBitsFrom(file, sec.common_end_bit, geom_bits);
    }
    const std::int64_t body_bits = body.BitPosition();
    const auto body_bytes = body.Take();
    io::BitWriter type_w;
    type_w.CopyBitsFrom(file, type_start_abs, type_bits);
    const auto type_bytes = type_w.Take();

    io::BitWriter main;
    main.AlignByte();
    const std::int64_t total_bits = type_bits + 32 + body_bits + handle_bits;
    const std::uint32_t new_ms = static_cast<std::uint32_t>((total_bits + 7) / 8);
    main.WriteMS(new_ms);
    main.CopyBitsFrom(type_bytes, 0, type_bits);
    main.WriteRL(static_cast<std::uint32_t>(type_bits + 32 + body_bits));
    main.CopyBitsFrom(body_bytes, 0, body_bits);
    main.CopyBitsFrom(handle_bytes, 0, handle_bits);
    main.AlignByte();
    main.WriteCrc16DwgFrom(0);
    auto out = main.Take();
    if (out.size() != sec.ms_consumed + new_ms + 2)
        return fail("POLYLINE_2D 头帧新 MS 宽度与源不符（本刀不接）");
    return out;
}

}
