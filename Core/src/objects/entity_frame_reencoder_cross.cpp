#include "entity_frame_reencoder_cross.hpp"

#include <string>
#include <utility>

#include "entity_frame_reencoder_ops.hpp"

#include "dwg/core/compression/crc.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/circle_geometry_codec.hpp"
#include "dwg/core/objects/handle_stream_writer.hpp"
#include "dwg/core/objects/line_geometry_codec.hpp"
#include "dwg/core/objects/mtext_geometry_codec.hpp"
#include "dwg/core/objects/table_geometry_codec.hpp"
#include "reader/entity_type_codes.hpp"

namespace dwg::core::objects {
namespace {

using entity_type_codes_internal::kTypeArc;
using entity_type_codes_internal::kTypeCircle;
using entity_type_codes_internal::kTypeLine;
using entity_type_codes_internal::kTypeMText;
using entity_type_codes_internal::kTypeRay;
using entity_type_codes_internal::kTypeSeqEnd;
using entity_type_codes_internal::kTypeShape;
using entity_type_codes_internal::kTypeTable;
using entity_type_codes_internal::kTypeXLine;

struct StringFooterInfo {
    std::int64_t stream_start = -1;
    std::uint32_t data_size = 0;
};

bool TryLocateStringFooter(std::span<const std::uint8_t> data, std::int64_t hs,
                           StringFooterInfo* out) {
    if (hs < 34 || hs > static_cast<std::int64_t>(data.size()) * 8) return false;
    try {
        io::BitReader br(data);
        br.SeekBits(hs - 1);
        if (!br.ReadB()) return false;
        br.SeekBits(hs - 17);
        const std::uint32_t low = br.ReadRS();
        int bits = 17;
        if ((low & 0x8000) != 0) {
            br.SeekBits(hs - 33);
            const std::uint32_t high = br.ReadRS();
            out->data_size = (low & 0x7FFFu) | (high << 15);
            bits = 33;
        } else {
            out->data_size = low;
        }
        out->stream_start = hs - bits - static_cast<std::int64_t>(out->data_size);
        return true;
    } catch (const io::BitStreamError&) {
        return false;
    }
}

}

static std::optional<ReencodedFrame> ReencodeCrossVersionMText(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion src_version,
    const format::TargetShape& dst, const EntityCommonSection& sec, std::int16_t type_code,
    std::int64_t hs, std::uint64_t frame_end, const GeometryEditMap* edits,
    Diagnostics& diags);

std::optional<ReencodedFrame> ReencodeCrossVersionFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion src_version,
    const format::TargetShape& dst, const EntityCommonSection& sec, std::int16_t type_code,
    std::int64_t hs, std::uint64_t frame_end, const GeometryEditMap* edits,
    Diagnostics& diags) {
    const std::uint64_t own_handle = sec.own.value;

    if (type_code == kTypeSeqEnd && IsR2010Plus(src_version) &&
        dst.version == DwgVersion::kAc1024) {
        static constexpr std::uint8_t kNativeAc1024SeqEnd[21] = {
            0x10, 0x00, 0x2e, 0x01, 0x80, 0xc0, 0x68, 0x3f, 0xa1, 0x75, 0x00,
            0x01, 0x0e, 0xb0, 0x40, 0x94, 0x80, 0xaa, 0x7f, 0xfc, 0x99};
        const auto span = std::span<const std::uint8_t>(kNativeAc1024SeqEnd);
        if ((frame_end - ms_start == 21 || frame_end - ms_start == 22) &&
            sec.own.value != 0) {
            EntityHandleStream es;
            std::string why;
            if (TryParseEntityHandleStream(data, ms_start, sec, src_version, &es, &why) &&
                !es.has_xdic_slot && !es.has_links_slots && !es.has_ltype_slot &&
                !es.has_material_slot && !es.has_shadow_slot && !es.has_plotstyle_slot &&
                es.type_axis.empty()) {
                io::BitWriter w;
                w.CopyBitsFrom(span, 0, 106);
                const std::int64_t refs_start = w.BitPosition();
                w.WriteHandleRef(es.owner.code, es.owner.value);
                w.WriteHandleRef(es.layer.code, es.layer.value);
                if (w.BitPosition() - refs_start == 40) {
                    w.CopyBitsFrom(span, 146, 6);
                    if (w.BitPosition() == 152) {
                        w.WriteCrc16DwgFrom(0);
                        auto bytes = w.Take();
                        EntityCommonSection got;
                        EntityHandleStream ghs;
                        if (bytes.size() == 21 &&
                            TryParseEntityCommonSection(bytes, 0, dst.version, &got, &why) &&
                            got.own.value == sec.own.value &&
                            TryParseEntityHandleStream(bytes, 0, got, dst.version, &ghs, &why) &&
                            ghs.owner.Resolve(got.own.value) ==
                                es.owner.Resolve(sec.own.value) &&
                            ghs.layer.Resolve(got.own.value) ==
                                es.layer.Resolve(sec.own.value)) {
                            ReencodedFrame out;
                            out.bytes = std::move(bytes);
                            out.handle = own_handle;
                            out.type_code = type_code;
                            out.in_scope = true;
                            return out;
                        }
                    }
                }
            }
            diags.Info("帧重编码: SEQEND 窄模板不符（h=0x" + Hex64(own_handle) +
                       "），按既有路径具名保留");
        }
    }
    const bool encoded_family =
        type_code == kTypeLine || type_code == kTypeCircle || type_code == kTypeArc ||
        type_code == kTypeRay || type_code == kTypeXLine || type_code == kTypeShape ||
        type_code == kTypeSeqEnd || type_code == kTypeTable || type_code == kTypeMText;

    const bool generic_r2010 = !encoded_family && IsR2010Plus(src_version) && dst.r2010_plus;
    if (!encoded_family && !generic_r2010) {
        diags.Warn("帧重编码: 跨档族尚未建模（t=" + std::to_string(type_code) +
                   "，h=0x" + Hex64(own_handle) + "）");
        return std::nullopt;
    }

    if (type_code == kTypeMText) {
        return ReencodeCrossVersionMText(data, ms_start, src_version, dst, sec, type_code, hs,
                                         frame_end, edits, diags);
    }

    const std::int64_t src_geom_end =
        generic_r2010 ? hs : (IsR2007Plus(src_version) ? hs - 1 : hs);
    const std::int64_t src_geom_bits = src_geom_end - sec.common_end_bit;
    if (src_geom_bits <= 0 && type_code != kTypeSeqEnd) {
        diags.Warn("帧重编码: 跨档源几何区窗口不可信（t=" + std::to_string(type_code) + "）");
        return std::nullopt;
    }

    io::BitReader gr(data, 0);
    gr.SeekBits(sec.common_end_bit);

    io::BitWriter body;
    CommonSectionLoss loss;
    WriteEntityCommonSection(body, data, sec, src_version, dst, &loss);
    if (loss.true_color_dropped || loss.material_dropped || loss.visual_style_dropped) {
        std::string items;
        if (loss.true_color_dropped) items += "真彩 ";
        if (loss.material_dropped) items += "材质/阴影 ";
        if (loss.visual_style_dropped) items += "视觉样式 ";
        diags.Info("帧重编码: 跨档具名损失（h=0x" + Hex64(own_handle) + "）：" + items);
    }
    const std::int64_t body_geom_start = body.BitPosition();

    bool edited = false;
    bool wrote_string_region = false;
    std::string why;
    if (generic_r2010) {

        body.CopyBitsFrom(data, sec.common_end_bit, src_geom_end - sec.common_end_bit);
        wrote_string_region = true;
    }
    switch (type_code) {
        case kTypeLine: {
            LineGeometry g;
            if (!TryParseLineGeometry(gr, &g)) break;
            GeometryEditView view;
            view.line = &g;
            const auto st = ApplyEdit(edits, own_handle, type_code, view, &why);
            if (st == GeometryEditStatus::kRejected) {
                diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) + "，t=Line）：" + why);
                return std::nullopt;
            }
            WriteLineGeometry(body, g);
            edited = st == GeometryEditStatus::kApplied;
            break;
        }
        case kTypeCircle: {
            CircleGeometry g;
            if (!TryParseCircleGeometry(gr, &g)) break;
            GeometryEditView view;
            view.circle = &g;
            const auto st = ApplyEdit(edits, own_handle, type_code, view, &why);
            if (st == GeometryEditStatus::kRejected) {
                diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) + "，t=Circle）：" + why);
                return std::nullopt;
            }
            WriteCircleGeometry(body, g);
            edited = st == GeometryEditStatus::kApplied;
            break;
        }
        case kTypeArc: {
            ArcGeometry g;
            if (!TryParseArcGeometry(gr, &g)) break;
            GeometryEditView view;
            view.arc = &g;
            const auto st = ApplyEdit(edits, own_handle, type_code, view, &why);
            if (st == GeometryEditStatus::kRejected) {
                diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) + "，t=Arc）：" + why);
                return std::nullopt;
            }
            WriteArcGeometry(body, g);
            edited = st == GeometryEditStatus::kApplied;
            break;
        }
        case kTypeRay:
        case kTypeXLine: {

            body.CopyBitsFrom(data, sec.common_end_bit, src_geom_bits);
            break;
        }
        case kTypeShape: {

            body.CopyBitsFrom(data, sec.common_end_bit, src_geom_bits);
            break;
        }
        case kTypeSeqEnd: {

            body.CopyBitsFrom(data, sec.common_end_bit, src_geom_bits);
            break;
        }
        case kTypeTable: {

            if (IsR2010Plus(src_version) != dst.r2010_plus) {

                diags.Warn("帧重编码: TABLE 厚/薄跨 R2010 边界（本入口未接句柄轴重排），拒；"
                           "type=530 h=0x" + Hex64(own_handle));
                return std::nullopt;
            }
            TableGeometryValue g;
            io::BitReader tstring{data};
            if (IsR2007Plus(src_version)) {
                StringFooterInfo footer;
                if (TryLocateStringFooter(data, hs, &footer)) {
                    tstring.SeekBits(footer.stream_start);
                    tstring.SetStringMode(io::StringMode::kTu);
                    gr.AttachStringStream(&tstring);
                }
            }
            if (!TryParseTableFrame(gr, src_version, &g)) break;
            GeometryEditView view;
            view.table = &g;
            const auto st = ApplyEdit(edits, own_handle, type_code, view, &why);
            if (st == GeometryEditStatus::kRejected) {
                diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) + "，t=TABLE）：" +
                           why);
                return std::nullopt;
            }
            if (!WriteTableFrame(body, dst.version, g, &diags)) break;
            wrote_string_region = g.has_string_region;
            edited = st == GeometryEditStatus::kApplied;
            break;
        }
        default:
            break;
    }

    const bool table_frame = type_code == kTypeTable;
    if (!table_frame && body.BitPosition() - body_geom_start != src_geom_bits) {
        diags.Warn("帧重编码: 跨档几何区解析不闭合（t=" + std::to_string(type_code) + "，写=" +
                   std::to_string(body.BitPosition() - body_geom_start) + " 源=" +
                   std::to_string(src_geom_bits) + "）");
        return std::nullopt;
    }

    if (!wrote_string_region && dst.r2007_plus) body.WriteB(false);

    EntityHandleStream es;
    if (!TryParseEntityHandleStream(data, ms_start, sec, src_version, &es, &why)) {
        diags.Warn("帧重编码: 跨档句柄流解析失败（h=0x" + Hex64(own_handle) + "）：" + why);
        return std::nullopt;
    }
    io::BitWriter handles;
    if (!TryWriteEntityHandleStream(handles, es, sec.common, src_version, type_code, dst, &why,
                                     generic_r2010)) {
        diags.Warn("帧重编码: 跨档句柄流拒写（h=0x" + Hex64(own_handle) + "）：" + why);
        return std::nullopt;
    }

    io::BitWriter type;
    if (dst.r2010_plus) {
        type.WriteBOT(type_code);
    } else {
        type.WriteBS(type_code);
    }
    const std::int64_t type_bits = type.BitPosition();
    const std::int64_t body_bits = body.BitPosition();
    const std::int64_t handle_bits = handles.BitPosition();
    const auto type_bytes = type.Take();
    const auto body_bytes = body.Take();
    const auto handle_bytes = handles.Take();

    io::BitWriter frame;
    const std::size_t crc_start = frame.BytePosition();
    if (!dst.r2010_plus) {

        const std::int64_t total_bits = type_bits + 32 + body_bits + handle_bits;
        frame.WriteMS(static_cast<std::uint32_t>((total_bits + 7) / 8));
        frame.CopyBitsFrom(type_bytes, 0, type_bits);
        frame.WriteRL(static_cast<std::uint32_t>(type_bits + 32 + body_bits));
        frame.CopyBitsFrom(body_bytes, 0, body_bits);
        frame.CopyBitsFrom(handle_bytes, 0, handle_bits);
        frame.AlignByte();
    } else {

        const std::int64_t p = type_bits + body_bits;
        const std::int64_t q = p + handle_bits;
        const int pad = static_cast<int>((8 - (q % 8)) % 8);
        const std::uint32_t size = static_cast<std::uint32_t>((q + pad) / 8);
        const std::uint32_t hs_field = static_cast<std::uint32_t>(handle_bits + pad);
        if (size == 0) {
            diags.Warn("帧重编码: 跨档目标帧为空");
            return std::nullopt;
        }
        frame.WriteMS(size);
        frame.WriteUMC(hs_field);
        frame.CopyBitsFrom(type_bytes, 0, type_bits);
        frame.CopyBitsFrom(body_bytes, 0, body_bits);
        frame.CopyBitsFrom(handle_bytes, 0, handle_bits);
        frame.AlignByte();
    }
    frame.WriteCrc16DwgFrom(crc_start);
    auto bytes = frame.Take();

    ReencodedFrame out;
    out.resized = bytes.size() != frame_end - ms_start;
    out.bytes = std::move(bytes);
    out.geometry_reencoded = true;
    out.edited = edited;
    out.handle = own_handle;
    out.in_scope = true;
    out.type_code = type_code;
    return out;
}

std::optional<ReencodedFrame> ReencodeCrossVersionMText(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion src_version,
    const format::TargetShape& dst, const EntityCommonSection& sec, std::int16_t type_code,
    std::int64_t hs, std::uint64_t frame_end, const GeometryEditMap* edits,
    Diagnostics& diags) {
    const std::uint64_t own_handle = sec.own.value;
    std::string why;

    io::BitReader strings{data};
    std::int64_t string_stream_start = -1;
    const bool src_r2007 = IsR2007Plus(src_version);
    if (src_r2007) {
        StringFooterInfo footer;
        if (!TryLocateStringFooter(data, hs, &footer)) {
            diags.Warn("帧重编码: MTEXT 源帧无集中串区（h=0x" + Hex64(own_handle) + "），拒");
            return std::nullopt;
        }
        string_stream_start = footer.stream_start;
        strings.SeekBits(string_stream_start);
        strings.SetStringMode(io::StringMode::kTu);
    }
    const std::int64_t src_geom_end = src_r2007 ? string_stream_start : hs;
    if (src_geom_end <= sec.common_end_bit) {
        diags.Warn("帧重编码: MTEXT 源几何区窗口不可信（h=0x" + Hex64(own_handle) + "）");
        return std::nullopt;
    }

    io::BitWriter body;
    CommonSectionLoss loss;
    WriteEntityCommonSection(body, data, sec, src_version, dst, &loss);
    const std::int64_t body_geom_start = body.BitPosition();

    io::BitReader gr(data, 0);
    gr.SeekBits(sec.common_end_bit);
    if (src_r2007) gr.AttachStringStream(&strings);
    MTextGeometry g;
    if (!TryParseMTextFrame(gr, src_r2007 ? &strings : nullptr, src_version, &g, src_geom_end)) {
        diags.Warn("帧重编码: MTEXT 几何区解析失败（h=0x" + Hex64(own_handle) + "）");
        return std::nullopt;
    }
    bool edited = false;
    GeometryEditView view;
    view.mtext = &g;
    const auto st = ApplyEdit(edits, own_handle, type_code, view, &why);
    if (st == GeometryEditStatus::kRejected) {
        diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) + "，t=MTEXT）：" + why);
        return std::nullopt;
    }
    edited = st == GeometryEditStatus::kApplied;
    WriteMTextFrame(body, src_version, dst.version, g, &diags);
    (void)body_geom_start;

    EntityHandleStream es;
    if (!TryParseEntityHandleStream(data, ms_start, sec, src_version, &es, &why)) {
        diags.Warn("帧重编码: MTEXT 跨档句柄流解析失败（h=0x" + Hex64(own_handle) + "）：" + why);
        return std::nullopt;
    }
    io::BitWriter handles;
    if (!TryWriteEntityHandleStream(handles, es, sec.common, src_version, type_code, dst, &why)) {
        diags.Warn("帧重编码: MTEXT 跨档句柄流拒写（h=0x" + Hex64(own_handle) + "）：" + why);
        return std::nullopt;
    }
    io::BitWriter type;
    if (dst.r2010_plus) {
        type.WriteBOT(type_code);
    } else {
        type.WriteBS(type_code);
    }
    const std::int64_t type_bits = type.BitPosition();
    const std::int64_t body_bits = body.BitPosition();
    const std::int64_t handle_bits = handles.BitPosition();
    const auto type_bytes = type.Take();
    const auto body_bytes = body.Take();
    const auto handle_bytes = handles.Take();

    io::BitWriter frame;
    const std::size_t crc_start = frame.BytePosition();
    if (!dst.r2010_plus) {
        const std::int64_t total_bits = type_bits + 32 + body_bits + handle_bits;
        frame.WriteMS(static_cast<std::uint32_t>((total_bits + 7) / 8));
        frame.CopyBitsFrom(type_bytes, 0, type_bits);
        frame.WriteRL(static_cast<std::uint32_t>(type_bits + 32 + body_bits));
        frame.CopyBitsFrom(body_bytes, 0, body_bits);
        frame.CopyBitsFrom(handle_bytes, 0, handle_bits);
        frame.AlignByte();
    } else {
        const std::int64_t p = type_bits + body_bits;
        const std::int64_t q = p + handle_bits;
        const int pad = static_cast<int>((8 - (q % 8)) % 8);
        const std::uint32_t size = static_cast<std::uint32_t>((q + pad) / 8);
        const std::uint32_t hs_field = static_cast<std::uint32_t>(handle_bits + pad);
        if (size == 0) {
            diags.Warn("帧重编码: MTEXT 跨档目标帧为空");
            return std::nullopt;
        }
        frame.WriteMS(size);
        frame.WriteUMC(hs_field);
        frame.CopyBitsFrom(type_bytes, 0, type_bits);
        frame.CopyBitsFrom(body_bytes, 0, body_bits);
        frame.CopyBitsFrom(handle_bytes, 0, handle_bits);
        frame.AlignByte();
    }
    frame.WriteCrc16DwgFrom(crc_start);
    auto bytes = frame.Take();

    ReencodedFrame out;
    out.resized = bytes.size() != frame_end - ms_start;
    out.bytes = std::move(bytes);
    out.geometry_reencoded = true;
    out.edited = edited;
    out.handle = own_handle;
    out.in_scope = true;
    out.type_code = type_code;
    return out;
}

}
