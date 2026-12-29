#include "dwg/core/objects/entity_frame_reencoder.hpp"
#include "entity_frame_reencoder_block.hpp"
#include "entity_frame_reencoder_companion.hpp"
#include "entity_frame_reencoder_cross.hpp"
#include "entity_frame_reencoder_geometry.hpp"
#include "entity_frame_reencoder_growth.hpp"
#include "entity_frame_reencoder_chain.hpp"
#include "entity_frame_reencoder_tail.hpp"
#include "entity_frame_reencoder_ops.hpp"
#include "dwg/core/objects/r2010_bit_insert.hpp"
#include "entity_frame_reencoder_scope.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include "dwg/core/compression/crc.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/format/class_table.hpp"
#include "dwg/core/format/target_shape.hpp"
#include "dwg/core/objects/circle_geometry_codec.hpp"
#include "dwg/core/objects/dimension_geometry_codec.hpp"
#include "dwg/core/objects/ellipse_geometry_codec.hpp"
#include "dwg/core/objects/object_frame_rekey.hpp"
#include "dwg/core/objects/entity_common_section.hpp"
#include "dwg/core/objects/handle_stream_transcode.hpp"
#include "dwg/core/format/target_shape.hpp"
#include "dwg/core/objects/face3d_geometry_codec.hpp"
#include "dwg/core/objects/handle_stream_writer.hpp"
#include "dwg/core/objects/hatch_geometry_codec.hpp"
#include "dwg/core/objects/insert_geometry_codec.hpp"
#include "dwg/core/objects/leader_geometry_codec.hpp"
#include "dwg/core/objects/line_geometry_codec.hpp"
#include "dwg/core/objects/lw_polyline_geometry_codec.hpp"
#include "dwg/core/objects/mleader_geometry_codec.hpp"
#include "dwg/core/objects/mline_geometry_codec.hpp"
#include "dwg/core/objects/modeler_geometry_codec.hpp"
#include "dwg/core/objects/mtext_geometry_codec.hpp"
#include "dwg/core/objects/point_geometry_codec.hpp"
#include "dwg/core/objects/polyline2d_geometry_codec.hpp"
#include "dwg/core/objects/solid_geometry_codec.hpp"
#include "dwg/core/objects/spline_geometry_codec.hpp"
#include "dwg/core/objects/table_companion_codec.hpp"
#include "dwg/core/objects/table_geometry_codec.hpp"
#include "dwg/core/objects/text_geometry_codec.hpp"
#include "dwg/core/objects/tolerance_geometry_codec.hpp"
#include "dwg/core/objects/viewport_geometry_codec.hpp"
#include "dwg/core/objects/wipeout_geometry_codec.hpp"
#include "reader/entity_type_codes.hpp"

namespace dwg::core::objects {

namespace {

bool IsRayXLineCrossBypass(std::int16_t type_code, DwgVersion src, DwgVersion dst) {
    return (type_code == entity_type_codes_internal::kTypeRay ||
            type_code == entity_type_codes_internal::kTypeXLine) &&
           src != dst;
}

}

namespace detail {

static std::optional<ReencodedFrame> TryReencodeSeqEndNarrow(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion src_version,
    DwgVersion dst_version, const EntityCommonSection& sec, std::uint64_t frame_end,
    Diagnostics& diags) {
    if (src_version == dst_version ||
        (dst_version != DwgVersion::kAc1024 && dst_version != DwgVersion::kAc1027 &&
         dst_version != DwgVersion::kAc1032) ||
        !IsR2010Plus(src_version))
        return std::nullopt;
    const bool seq_r2013 = dst_version != DwgVersion::kAc1024;
    static constexpr std::uint8_t kNative[21] = {0x10, 0x00, 0x2e, 0x01, 0x80, 0xc0,
                                                 0x68, 0x3f, 0xa1, 0x75, 0x00, 0x01,
                                                 0x0e, 0xb0, 0x40, 0x94, 0x80, 0xaa,
                                                 0x7f, 0xfc, 0x99};
    static constexpr std::uint8_t kNative2013[21] = {
        0x10, 0x00, 0x2d, 0x01, 0x80, 0xc0, 0x68, 0x3f, 0xa1, 0x5a, 0x80,
        0x00, 0x87, 0x58, 0x20, 0x4a, 0x40, 0x55, 0x3f, 0x68, 0xc5};
    const auto tpl = std::span<const std::uint8_t>(seq_r2013 ? kNative2013 : kNative);
    const std::uint64_t total = frame_end - ms_start;
    if ((total < 21 || total > 24) || sec.own.value == 0) return std::nullopt;
    EntityHandleStream es;
    std::string why;
    if (!TryParseEntityHandleStream(data, ms_start, sec, src_version, &es, &why)) return std::nullopt;
    if (es.has_xdic_slot || es.has_links_slots || es.has_ltype_slot || es.has_material_slot ||
        es.has_shadow_slot || es.has_plotstyle_slot || !es.type_axis.empty())
        return std::nullopt;
    io::BitWriter w;
    if (seq_r2013) {

        w.CopyBitsFrom(tpl, 0, 34);
        w.WriteHandleRef(4, sec.own.value);
        w.CopyBitsFrom(tpl, 66, 41);
    } else {
        w.CopyBitsFrom(tpl, 0, 106);
    }
    const std::int64_t refs_start = w.BitPosition();
    if (seq_r2013) {
        const std::uint64_t owner_abs = es.owner.Resolve(sec.own.value);
        const std::uint64_t rel = owner_abs >= sec.own.value ? owner_abs - sec.own.value
                                                             : sec.own.value - owner_abs;
        w.WriteHandleRef(12, rel);
    } else {
        w.WriteHandleRef(es.owner.code, es.owner.value);
    }
    w.WriteHandleRef(es.layer.code, es.layer.value);
    if (seq_r2013) {
        if (w.BitPosition() - refs_start != 40) return std::nullopt;
        w.CopyBitsFrom(tpl, 147, 5);
    } else {
        if (w.BitPosition() - refs_start != 40) return std::nullopt;
        w.CopyBitsFrom(tpl, 146, 6);
    }
    if (w.BitPosition() != 152) return std::nullopt;
    w.WriteCrc16DwgFrom(0);
    auto bytes = w.Take();
    EntityCommonSection got;
    EntityHandleStream ghs;
    if (bytes.size() != 21 ||
        !TryParseEntityCommonSection(bytes, 0, dst_version, &got, &why) ||
        got.own.value != sec.own.value ||
        !TryParseEntityHandleStream(bytes, 0, got, dst_version, &ghs, &why) ||
        ghs.owner.Resolve(got.own.value) != es.owner.Resolve(sec.own.value) ||
        ghs.layer.Resolve(got.own.value) != es.layer.Resolve(sec.own.value)) {
        diags.Info("帧重编码: SEQEND 窄模板不符（h=0x" + Hex64(sec.own.value) +
                   "），按既有路径具名保留");
        return std::nullopt;
    }
    ReencodedFrame out;
    out.bytes = std::move(bytes);
    out.handle = sec.own.value;
    out.type_code = 6;
    out.in_scope = true;
    return out;
}

std::optional<ReencodedFrame> ReencodeEntityFrameImpl(std::span<const std::uint8_t> data,
                                                     std::size_t ms_start, DwgVersion version,
                                                     DwgVersion dst_version, Diagnostics& diags,
                                                     const GeometryEditMap* edits,
                                                     const format::ClassTable* classes,
                                                     bool allow_resize,
                                                     const format::TargetShape* dst,
                                                     std::uint16_t legacy_codepage = 0,
                                                     const std::map<std::uint64_t,
                                                                    std::vector<std::uint8_t>>*
                                                         acis_payloads = nullptr,
                                                     const EntityChainStampMap* chain_stamps =
                                                         nullptr,
                                                     const ViewportVxStampMap* vx_stamps = nullptr) {

    std::size_t ms_consumed = 0;
    std::uint32_t ms_size = 0;
    if (!TryReadMs(data, ms_start, ms_consumed, ms_size) || ms_size == 0) {
        diags.Warn("帧重编码: MS 字段不可读");
        return std::nullopt;
    }

    std::size_t umc_len = 0;
    if (IsR2010Plus(version)) {

        try {
            io::BitReader ub(data, ms_start + ms_consumed);
            (void)ub.ReadUMC();
            umc_len = ub.BytePosition() - (ms_start + ms_consumed);
        } catch (const io::BitStreamError&) {
            diags.Warn("帧重编码: UMC 探针越界");
            return std::nullopt;
        }
    }
    const std::uint64_t frame_end = static_cast<std::uint64_t>(ms_start) + ms_consumed + umc_len +
                                    ms_size + 2;
    if (frame_end > data.size()) {
        diags.Warn("帧重编码: 帧界越出对象流");
        return std::nullopt;
    }

    std::int16_t raw_type_code = 0;

    std::size_t type_code_bits = 0;
    {
        io::BitReader tb(data, ms_start);
        tb.SeekBits(static_cast<std::int64_t>(ms_start + ms_consumed) * 8);
        if (IsR2010Plus(version)) {
            (void)tb.ReadUMC();
            raw_type_code = tb.ReadBOT();
        } else {
            raw_type_code = tb.ReadBS();
        }
        type_code_bits = static_cast<std::size_t>(tb.BitPosition()) -
                         static_cast<std::size_t>(ms_start + ms_consumed) * 8;
    }

    const bool class_routed = classes != nullptr && raw_type_code >= 500 &&
                              !classes->NameOf(raw_type_code).empty();
    const std::int16_t type_code =
        class_routed ? classes->Normalize(raw_type_code) : raw_type_code;

    const bool rayline_cross = IsRayXLineCrossBypass(type_code, version, dst_version);
    if ((!InReencodeScope(type_code) && !rayline_cross) ||
        (type_code >= 500 && !class_routed)) {
        std::string scope_note = "t=" + std::to_string(type_code);
        if (type_code != raw_type_code) {
            scope_note += "，原始码=" + std::to_string(raw_type_code) + "（经类表归一）";
        }

        diags.Info("帧重编码: 不在射程（" + scope_note + "，原样搬运）");
        ReencodedFrame raw;
        raw.bytes.assign(data.begin() + static_cast<std::ptrdiff_t>(ms_start),
                         data.begin() + static_cast<std::ptrdiff_t>(frame_end));

        const bool dst_r2013_plus = static_cast<std::uint16_t>(dst_version) >=
                                    static_cast<std::uint16_t>(DwgVersion::kAc1027);
        const bool src_r2013_plus = static_cast<std::uint16_t>(version) >=
                                    static_cast<std::uint16_t>(DwgVersion::kAc1027);
        if (dst_r2013_plus && !src_r2013_plus && dst_version != version &&
            std::getenv("DWG_NO_R2013_DS_INSERT") == nullptr) {
            EntityCommonSection carry_sec;
            std::string sec_why;
            const bool carry_parsed =
                TryParseEntityCommonSection(data, ms_start, version, &carry_sec, &sec_why);
            if (carry_parsed && carry_sec.xdic_missing_bit >= 0) {

                std::vector<std::uint8_t> flipped = raw.bytes;
                const auto flip_bit = static_cast<std::size_t>(
                    carry_sec.xdic_missing_bit - static_cast<std::int64_t>(ms_start) * 8);
                if (flip_bit / 8 < flipped.size() && !carry_sec.common.is_xdic_missing) {
                    flipped[flip_bit / 8] = static_cast<std::uint8_t>(
                        flipped[flip_bit / 8] | (0x80u >> (flip_bit % 8)));
                }
                std::vector<std::uint8_t> inserted;
                std::string ins_why;

                const std::int64_t frame_rel_bit =
                    carry_sec.xdic_missing_bit - static_cast<std::int64_t>(ms_start) * 8;

                std::int64_t drop_pad_from = -1;
                {
                    EntityHandleStream hs_probe;
                    std::string hs_why;
                    if (TryParseEntityHandleStream(data, ms_start, carry_sec, version, &hs_probe,
                                                   &hs_why) &&
                        hs_probe.pad_bits > 0) {
                        drop_pad_from = hs_probe.end_bit - hs_probe.pad_bits -
                                        static_cast<std::int64_t>(ms_start) * 8;
                    }
                }
                if (TryInsertBitInR2010Frame(std::span<const std::uint8_t>(flipped),
                                             frame_rel_bit + 1, false, dst_version, &inserted,
                                             &ins_why, drop_pad_from)) {
                    raw.bytes = std::move(inserted);
                } else {
                    diags.Info("帧重编码: 射程外帧补 ds 位失败（h=0x" + Hex64(carry_sec.own.value) +
                               "，t=" + std::to_string(type_code) + "）：" + ins_why);
                }
            }
        }
        raw.in_scope = false;
        raw.type_code = type_code;
        return raw;
    }

    if (type_code == kTypeTableContent || type_code == kTypeTableGeometry) {
        return ReencodeCompanionFrame(data, ms_start, ms_consumed, umc_len, ms_size,
                                      frame_end, version, dst_version, raw_type_code, type_code,
                                      edits, diags);
    }

    EntityCommonSection sec;
    std::string why;
    if (!TryParseEntityCommonSection(data, ms_start, version, &sec, &why)) {
        diags.Warn("帧重编码: 公共段解不动（" + why + "）");
        return std::nullopt;
    }
    const std::uint64_t own_handle = sec.own.value;
    const std::uint64_t crc_pos = frame_end - 2;
    if (type_code == 0x06) {
        if (auto seq = TryReencodeSeqEndNarrow(data, ms_start, version, dst_version, sec,
                                               frame_end, diags))
            return seq;
    }

    const ChainWriteContext chain = ChainWrite(chain_stamps, sec, own_handle, type_code, version, dst_version);

    const std::int64_t hs = EntityHandleStreamStartBit(data, ms_start, sec, version);
    if (hs <= 0) {
        diags.Warn("帧重编码: 句柄流起点不可定位");
        return std::nullopt;
    }

    if (dst == nullptr && dst_version != version && type_code == 0x06) {
        const auto seq_shape = format::TargetShape::ForVersion(dst_version, legacy_codepage);
        return ReencodeCrossVersionFrame(data, ms_start, version, seq_shape, sec, type_code, hs,
                                         frame_end, edits, diags);
    }

    if (dst == nullptr && dst_version != version &&
        IsRayXLineCrossBypass(type_code, version, dst_version)) {
        const auto rayline_shape = format::TargetShape::ForVersion(dst_version, legacy_codepage);
        return ReencodeCrossVersionFrame(data, ms_start, version, rayline_shape, sec, type_code,
                                         hs, frame_end, edits, diags);
    }

    if (dst == nullptr && dst_version != version && type_code == kTypeShape) {
        const auto shape_shape = format::TargetShape::ForVersion(dst_version, legacy_codepage);
        return ReencodeCrossVersionFrame(data, ms_start, version, shape_shape, sec, type_code,
                                         hs, frame_end, edits, diags);
    }

    if (dst != nullptr && dst->version != version) {

        const bool same_handle_family = IsR2010Plus(version) && dst->r2010_plus;
        if ((class_routed || type_code != raw_type_code) && !same_handle_family) {
            diags.Warn("帧重编码: 类表实体跨档尚未建模（原始码=" +
                       std::to_string(raw_type_code) + "，规范码=" +
                       std::to_string(type_code) + "）");
            return std::nullopt;
        }
        return ReencodeCrossVersionFrame(data, ms_start, version, *dst, sec, type_code, hs,
                                         frame_end, edits, diags);
    }

    const std::int64_t frame_base = static_cast<std::int64_t>(ms_start) * 8;

    const bool src_r2010 = IsR2010Plus(version);
    const bool dst_r2010 = IsR2010Plus(dst_version);
    const bool cross_family = src_r2010 != dst_r2010;
    io::BitWriter w;
    io::BitWriter body;
    io::BitWriter& bw = cross_family ? body : w;

    std::int64_t local_handle_stream_bit = -1;
    if (!cross_family) {

        w.CopyBitsFrom(data, frame_base, sec.section_start_bit - frame_base);
    } else {

        if (dst_r2010) {
            bw.WriteBOT(raw_type_code);
        } else {
            bw.WriteBS(raw_type_code);
            bw.WriteRL(0);
        }
    }

    const bool version_delta = dst_version != version;
    CommonSectionLoss loss;
    {

        if (version_delta) {
            WriteVersionDeltaCommonSection(bw, data, chain.sec, version, dst_version, hs, &loss);
        } else {

            WriteEntityCommonSection(bw, data, sec, version);
        }
    }
    if (loss.true_color_dropped || loss.material_dropped || loss.visual_style_dropped) {

        std::string note = "帧重编码: 目标档无承载位（h=0x" + Hex64(own_handle);
        if (loss.true_color_dropped) note += "，真彩→ACI";
        if (loss.material_dropped) note += "，材质/阴影标志";
        if (loss.visual_style_dropped) note += "，视觉样式位";
        note += "）";
        diags.Info(note);
    }

    if (!version_delta && frame_base + w.BitPosition() != sec.common_end_bit) {
        diags.Warn("帧重编码: 公共段重发未落几何起点（写=" +
                   std::to_string(frame_base + w.BitPosition()) + " 期望=" +
                   std::to_string(sec.common_end_bit) + "）");
        return std::nullopt;
    }

    io::BitReader gr(data, 0);

    gr.SeekBits(sec.common_end_bit); gr.SetLegacyCodepage(legacy_codepage);
    bool geometry_reencoded = false;

    io::BitReader strings_br(data);
    io::BitReader* strings = nullptr;
    std::int64_t string_stream_start = -1;
    if (WritesStringRegion(type_code) && IsR2007Plus(version)) {
        StringFooterInfo footer;
        if (TryLocateStringFooter(data, hs, &footer)) {
            string_stream_start = footer.stream_start;
            strings_br.SeekBits(footer.stream_start);
            strings_br.SetStringMode(io::StringMode::kTu);
            strings = &strings_br;
        }
    }
    bool wrote_string_region = false, src_geom_ends_at_hs = false;

    bool edited = false;
    GeometryFrameInput geom_in;
    geom_in.data = data;
    geom_in.version = version;
    geom_in.dst_version = dst_version;
    geom_in.type_code = type_code;
    geom_in.hs = hs;
    geom_in.string_stream_start = string_stream_start;
    geom_in.own_handle = own_handle;
    geom_in.sec = &sec;
    geom_in.edits = edits;
    geom_in.acis_payloads = acis_payloads;
    geom_in.gr = &gr;
    geom_in.strings = strings;
    geom_in.bw = &bw;
    geom_in.w = &w;
    geom_in.diags = &diags;
    GeometryFrameOutcome geom_out;
    if (!ReencodeEntityGeometryFrame(geom_in, &geom_out)) return std::nullopt;
    geometry_reencoded = geom_out.geometry_reencoded;
    wrote_string_region = geom_out.wrote_string_region;
    edited = geom_out.edited;
    src_geom_ends_at_hs = geom_out.src_geom_ends_at_hs;
    const bool table_down = geom_out.table_down;
    const std::int32_t table_cols = geom_out.table_cols;
    const std::int32_t table_rows = geom_out.table_rows;
    const bool table_up = geom_out.table_up;
    if (!geometry_reencoded) {

        diags.Warn("帧重编码: 几何区 codec 解析失败（t=" + std::to_string(type_code) + "）");

        return std::nullopt;
    }

    const std::int64_t expect_geom_end =
        (wrote_string_region || src_geom_ends_at_hs || IsBlockMarkerType(type_code))
            ? hs
            : (IsR2007Plus(version) ? hs - 1 : hs);
    std::int64_t delta_bits = frame_base + w.BitPosition() - expect_geom_end;
    if (delta_bits != 0) {
        if (!allow_resize) {
            diags.Warn("帧重编码: 几何区重发未落几何末（写=" +
                       std::to_string(frame_base + w.BitPosition()) + " 期望=" +
                       std::to_string(expect_geom_end) + "，t=" + std::to_string(type_code) +
                       "）——同长改值要求帧位长不变；变长编辑请走 allow_resize 通道");
            return std::nullopt;
        }

        if (edited && wrote_string_region && IsR2010Plus(dst_version) &&
            !IsBlockMarkerType(type_code)) {
            const int pad = static_cast<int>((8 - (delta_bits & 7)) & 7);
            if (pad != 0) {
                const std::int64_t geom_end_bit = bw.BitPosition();
                auto raw = bw.Take();
                io::BitReader fr(raw);
                fr.SeekBits(geom_end_bit - 17);
                std::uint32_t data_size = fr.ReadRS();
                int footer_bits = 17;
                if ((data_size & 0x8000) != 0) {
                    fr.SeekBits(geom_end_bit - 33);
                    data_size = (data_size & 0x7FFFu) |
                                (static_cast<std::uint32_t>(fr.ReadRS()) << 15);
                    footer_bits = 33;
                }
                io::BitWriter rew;
                rew.CopyBitsFrom(raw, 0, geom_end_bit - footer_bits);
                for (int i = 0; i < pad; ++i) rew.WriteB(false);
                const std::uint32_t padded = data_size + static_cast<std::uint32_t>(pad);
                if (padded < 0x8000u) {
                    rew.WriteRS(static_cast<std::uint16_t>(padded));
                } else {
                    rew.WriteRS(static_cast<std::uint16_t>((padded >> 15) & 0x7FFFu));
                    rew.WriteRS(static_cast<std::uint16_t>((padded & 0x7FFFu) | 0x8000u));
                }
                rew.WriteB(true);
                bw = std::move(rew);
                delta_bits = frame_base + bw.BitPosition() - expect_geom_end;
            }
        }
    }

    bool ac1021_tail_fix = false;
    TailFrameInput tail_in;
    tail_in.data = data;
    tail_in.ms_start = ms_start;
    tail_in.crc_pos = crc_pos;
    tail_in.hs = hs;
    tail_in.expect_geom_end = expect_geom_end;
    tail_in.delta_bits = delta_bits;
    tail_in.delta_bits_out = &delta_bits;
    tail_in.type_code = type_code;
    tail_in.own_handle = own_handle;
    tail_in.version = version;
    tail_in.dst_version = dst_version;
    tail_in.sec = &sec;
    tail_in.wrote_string_region = wrote_string_region;
    tail_in.table_down = table_down;
    tail_in.table_cols = table_cols;
    tail_in.table_rows = table_rows;
    tail_in.table_up = table_up;
    tail_in.table_up_cols = table_cols;
    tail_in.table_up_rows = table_rows;
    tail_in.table_cell_has_content = &geom_out.table_cell_has_content;
    tail_in.bw = &bw;
    tail_in.diags = &diags;
    tail_in.chain_stamp = chain.stamp;
    tail_in.chain_write_sec = &chain.sec;
    tail_in.mleader_line_count = static_cast<std::size_t>(geom_out.mleader_line_count);
    tail_in.ac1021_tail_fix = &ac1021_tail_fix;

    if (type_code == kTypeViewport &&
        ((vx_stamps != nullptr && dst_version == DwgVersion::kAc1015 &&
          version != DwgVersion::kAc1015) ||
         (dst_version == DwgVersion::kAc1021 && !IsR2007Plus(version)))) {
        tail_in.viewport_vx_stamp = true;
        const bool vx_1015 = vx_stamps != nullptr && dst_version == DwgVersion::kAc1015 &&
                             version != DwgVersion::kAc1015;
        if (vx_1015) {
            const auto it = vx_stamps->find(own_handle);
            if (it != vx_stamps->end()) {
                tail_in.vx_record_handle = it->second.record_handle;
                tail_in.viewport_prev = it->second.prev;
                tail_in.viewport_next = it->second.next;

                if (it->second.paper_space && it->second.layer_zero_handle != 0)
                    tail_in.viewport_force_layer = it->second.layer_zero_handle;
            }
        }

        tail_in.viewport_frozen_layers =
            vx_1015 ? geom_out.viewport_frozen_layers : 0;
    }
    if (!AssembleEntityFrameTail(tail_in, &local_handle_stream_bit)) return std::nullopt;

    std::vector<std::uint8_t> bytes; bool resized = false;
    if (cross_family) {

        bytes = AssembleCrossFamilyFrame(body, ms_consumed, dst_r2010,
                                         local_handle_stream_bit,
                                         TargetPadsWithOne(dst_version));
        resized = true;
    } else if (delta_bits == 0 && allow_resize &&
               static_cast<std::int64_t>(crc_pos) * 8 != frame_base + w.BitPosition()) {

        if (!FinishFrameWithHandleStreamGrowth(
                w, frame_base, static_cast<std::int64_t>(crc_pos) * 8, ms_consumed, umc_len,
                IsR2010Plus(version), own_handle, type_code, diags, &bytes, &resized))
            return std::nullopt;
    } else if (delta_bits == 0) {
        if (frame_base + w.BitPosition() != static_cast<std::int64_t>(crc_pos) * 8) {
            diags.Warn("帧重编码: 写出游标未落 CRC 边界");
            return std::nullopt;
        }
        w.WriteCrc16DwgFrom(0);
        bytes = w.Take();

        if (bytes.size() != frame_end - ms_start) {
            diags.Warn("帧重编码: 重发帧长不等（写=" + std::to_string(bytes.size()) + " 源=" +
                       std::to_string(frame_end - ms_start) + "，t=" +
                       std::to_string(type_code) + "）");
            return std::nullopt;
        }
    } else {

        if (!FinishVariableLengthSameFamilyFrame(
                w, ms_consumed, umc_len, IsR2010Plus(version), delta_bits, sec.bitsize,
                type_code_bits, type_code, diags, &bytes, &resized,
                local_handle_stream_bit, TargetPadsWithOne(dst_version)))
            return std::nullopt;
    }

    ReencodedFrame out;
    out.bytes = std::move(bytes);
    out.geometry_reencoded = geometry_reencoded;
    out.edited = edited;
    out.resized = resized;
    out.handle = own_handle;
    out.in_scope = true;
    out.type_code = type_code;
    return out;
}

}

EntityFrameReencodeResult ReencodeEntityFrameToChecked(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion source_version,
    DwgVersion target_version, Diagnostics& diags, const GeometryEditMap* edits,
    const format::ClassTable* classes, std::uint16_t legacy_codepage,
const std::map<std::uint64_t, std::vector<std::uint8_t>>* acis_payloads,
    const EntityChainStampMap* chain_stamps, const ViewportVxStampMap* vx_stamps) {
    EntityFrameReencodeResult result;
    const std::size_t diag_begin = diags.Count();
    auto frame = ReencodeEntityFrameTo(data, ms_start, source_version, target_version, diags, edits,
                                       classes, legacy_codepage, acis_payloads, chain_stamps,
                                       vx_stamps);
    if (frame) {
        result.status = EntityFrameReencodeStatus::kReencoded;
        result.frame = std::move(*frame);
        return result;
    }
    for (std::size_t i = diag_begin; i < diags.Count(); ++i) {
        if (!result.why.empty()) result.why += "；";
        result.why += diags.Items()[i].message;
    }
    if (result.why.empty()) result.why = "帧重编码失败（无诊断）";

    std::int16_t type_code = 0;
    {
        std::size_t consumed = 0;
        std::uint32_t ms_size = 0;
        if (TryReadMs(data, ms_start, consumed, ms_size)) {
            try {
                io::BitReader tb(data);
                tb.SeekBits(static_cast<std::int64_t>(ms_start + consumed) * 8);
                if (IsR2010Plus(source_version)) {
                    (void)tb.ReadUMC();
                    type_code = tb.ReadBOT();
                } else {
                    type_code = tb.ReadBS();
                }
            } catch (const io::BitStreamError&) {
                type_code = 0;
            }
        }
    }
    const bool string_shape_in_range =
        IsR2007Plus(source_version) && !IsR2007Plus(target_version) &&
        WritesStringRegion(type_code);

    const bool rayline_cross =
        IsRayXLineCrossBypass(type_code, source_version, target_version);
    result.status = (string_shape_in_range || rayline_cross)
                        ? EntityFrameReencodeStatus::kRefused
                        : EntityFrameReencodeStatus::kOutOfScope;
    if (rayline_cross) {
        if (!result.why.empty()) result.why += "；";
        result.why += "type=" + std::to_string(type_code) + " " +
                      std::string(GetVersionName(source_version)) + " → " +
                      std::string(GetVersionName(target_version));
    }
    return result;
}

}
