#include "entity_frame_reencoder_tail.hpp"

#include <cstddef>

#include "entity_frame_reencoder_block.hpp"
#include "entity_frame_reencoder_chain.hpp"
#include "entity_frame_reencoder_ops.hpp"
#include "entity_frame_reencoder_scope.hpp"
#include "entity_frame_reencoder_tail_cross.hpp"
#include "dwg/core/format/target_shape.hpp"
#include "dwg/core/objects/handle_stream_transcode.hpp"
#include "dwg/core/objects/handle_stream_writer.hpp"
#include "dwg/core/objects/table_geometry_codec.hpp"

namespace dwg::core::objects {

bool AssembleEntityFrameTail(const TailFrameInput& in, std::int64_t* local_handle_stream_bit) {
    if (local_handle_stream_bit == nullptr) return false;
    const auto& data = in.data;
    const std::uint64_t own_handle = in.own_handle;
    const std::int16_t type_code = in.type_code;
    const DwgVersion version = in.version;
    const DwgVersion dst_version = in.dst_version;
    const EntityCommonSection& sec = *in.sec;
    const std::int64_t hs = in.hs;
    const std::int64_t expect_geom_end = in.expect_geom_end;
    std::int64_t delta_bits = in.delta_bits;
    const std::uint64_t crc_pos = in.crc_pos;
    const std::size_t ms_start = in.ms_start;
    const bool version_delta = version != dst_version;
    const bool wrote_string_region = in.wrote_string_region;
    io::BitWriter& bw = *in.bw;
    Diagnostics& diags = *in.diags;
    *local_handle_stream_bit = -1;

    std::int64_t tail_local_handle_bit = -1;

    const std::int64_t tail_bits =
        static_cast<std::int64_t>(crc_pos) * 8 - expect_geom_end;
    if (tail_bits < 0) {
        diags.Warn("帧重编码: 几何区越过 CRC 边界");
        return false;
    }
    const bool same_handle_family = (version == DwgVersion::kAc1015) ==
                                    (dst_version == DwgVersion::kAc1015);
    if (IsBlockMarkerType(type_code)) {

        if (version == dst_version) {
            bw.CopyBitsFrom(data, hs, static_cast<std::int64_t>(crc_pos) * 8 - hs);
        } else if (same_handle_family) {
            tail_local_handle_bit = bw.BitPosition();
            EntityHandleStream handle_stream;
            std::string handle_why;
            if (!TryParseEntityHandleStream(data, ms_start, sec, version, &handle_stream,
                                            &handle_why) ||
                !TryWriteEntityHandleStream(bw, handle_stream, sec.common, version, type_code,
                                            format::TargetShape::ForVersion(dst_version),
                                            &handle_why)) {
                diags.Warn("帧重编码: 块标记句柄流跨档转写失败（h=0x" +
                           Hex64(own_handle) + "）：" + handle_why);
                return false;
            }
            const int target_pad = static_cast<int>((8 - (bw.BitPosition() & 7)) & 7);
            for (int i = 0; i < target_pad; ++i) bw.WriteB(true);
        } else {
            tail_local_handle_bit = bw.BitPosition();
            std::string hs_why;
            if (!TranscodeEntityHandleStream(data, hs, crc_pos * 8, sec, version, dst_version,
                                             type_code, bw, &hs_why)) {
                diags.Warn("帧重编码: 句柄流跨档转写失败（h=0x" + Hex64(own_handle) +
                           "）：" + hs_why);
                return false;
            }
        }
    } else if (in.table_down) {

        tail_local_handle_bit = bw.BitPosition();
        std::string hs_why;
        if (!WriteTableDownHandleStream(data, ms_start, sec, version, dst_version, type_code,
                                        in.table_cols, in.table_rows, bw, &hs_why)) {
            diags.Warn("帧重编码: TABLE 降版句柄流失败（h=0x" + Hex64(own_handle) +
                       "）：" + hs_why);
            return false;
        }
    } else if (in.table_up) {

        tail_local_handle_bit = bw.BitPosition();
        std::string hs_why;
        const std::vector<bool> empty_content;
        const std::vector<bool>& cell_content =
            in.table_cell_has_content != nullptr ? *in.table_cell_has_content : empty_content;
        if (!WriteTableUpHandleStream(data, ms_start, sec, version, dst_version, type_code,
                                      in.table_up_cols, in.table_up_rows, cell_content, bw,
                                      &hs_why)) {
            diags.Warn("帧重编码: TABLE 升档句柄流失败（h=0x" + Hex64(own_handle) +
                       "）：" + hs_why);
            return false;
        }
    } else if (in.viewport_vx_stamp) {

        tail_local_handle_bit = bw.BitPosition();
        EntityHandleStream vx_stream;
        std::string vx_why;
        if (!TryParseEntityHandleStream(data, ms_start, sec, version, &vx_stream, &vx_why)) {
            diags.Warn("帧重编码: 视口头槽——源句柄流解不动（h=0x" + Hex64(own_handle) +
                       "）：" + vx_why);
            return false;
        }
        const std::size_t frozen = in.viewport_frozen_layers > 0
                                       ? static_cast<std::size_t>(in.viewport_frozen_layers)
                                       : 0;

        if (dst_version == DwgVersion::kAc1021) {
            if (vx_stream.type_axis.size() < frozen + 3) {
                diags.Warn("帧重编码: AC1021 视口类型轴槽数不符（h=0x" + Hex64(own_handle) +
                           "，实=" + std::to_string(vx_stream.type_axis.size()) + " 期望>=" +
                           std::to_string(frozen + 3) + "）");
                return false;
            }

            vx_stream.type_axis.push_back(io::HandleReference{4, 0});
            vx_stream.type_axis.push_back(io::HandleReference{5, 0xF5});
            vx_stream.type_axis.push_back(io::HandleReference{4, 0});
            vx_stream.type_axis.push_back(io::HandleReference{3, 0});
            if (!TryWriteEntityHandleStream(bw, vx_stream, sec.common, version, type_code,
                                            format::TargetShape::ForVersion(dst_version),
                                            &vx_why, true)) {
                diags.Warn("帧重编码: AC1021 视口句柄流拒写（h=0x" + Hex64(own_handle) +
                           "）：" + vx_why);
                return false;
            }
            *local_handle_stream_bit = tail_local_handle_bit;
            return true;
        }
        const std::size_t src_tail = IsR2007Plus(version) ? 4 : 0;
        if (vx_stream.type_axis.size() != frozen + 3 + src_tail) {
            diags.Warn("帧重编码: 视口类型轴槽数不符（h=0x" + Hex64(own_handle) + "，实=" +
                       std::to_string(vx_stream.type_axis.size()) + " 期望=" +
                       std::to_string(frozen + 3 + src_tail) + "）");
            return false;
        }
        for (std::size_t i = 0; i < frozen; ++i) vx_stream.type_axis[i].code = 5;

        if (in.viewport_force_layer != 0) {
            vx_stream.layer.value = in.viewport_force_layer;
            if (vx_stream.layer.code == 0) vx_stream.layer.code = 5;
        }

        vx_stream.has_links_slots = true;
        vx_stream.prev = (in.viewport_prev != 0 && in.viewport_prev < own_handle)
                             ? io::HandleReference{12, own_handle - in.viewport_prev}
                             : io::HandleReference{4, 0};
        vx_stream.next = (in.viewport_next > own_handle)
                             ? io::HandleReference{10, in.viewport_next - own_handle}
                             : io::HandleReference{4, 0};
        vx_stream.type_axis.insert(
            vx_stream.type_axis.begin() + static_cast<std::ptrdiff_t>(frozen + 1),
            io::HandleReference{5, in.vx_record_handle});
        vx_stream.type_axis.resize(frozen + 4);
        if (!TryWriteEntityHandleStream(bw, vx_stream, sec.common, version, type_code,
                                        format::TargetShape::ForVersion(dst_version), &vx_why,
                                        true)) {
            diags.Warn("帧重编码: 视口头槽句柄流拒写（h=0x" + Hex64(own_handle) + "）：" +
                       vx_why);
            return false;
        }
    } else if (same_handle_family) {

        const bool ac1021_from_pre2007 =
            dst_version == DwgVersion::kAc1021 && !IsR2007Plus(version) &&
            std::getenv("DWG_AC1021_TAIL_LEGACY") == nullptr;
        if (ac1021_from_pre2007) {

            if (in.ac1021_tail_fix != nullptr) *in.ac1021_tail_fix = true;
            if (!wrote_string_region) {
                bw.WriteB(false);
                delta_bits += 1;
            }
        }
        tail_local_handle_bit = bw.BitPosition() + (hs - expect_geom_end);

        if (version_delta && delta_bits != 0) {
            EntityHandleStream hs_cap;
            std::string hs_why;
            const std::int64_t refs_end =
                TryParseEntityHandleStream(data, ms_start, sec, version, &hs_cap, &hs_why)
                    ? hs_cap.end_bit - hs_cap.pad_bits
                    : -1;
            if (refs_end > expect_geom_end) {
                bw.CopyBitsFrom(data, expect_geom_end, refs_end - expect_geom_end);
            } else {
                bw.CopyBitsFrom(data, expect_geom_end, tail_bits);
            }
        } else {
            bw.CopyBitsFrom(data, expect_geom_end, tail_bits);
        }
    } else {

        std::string hs_why;
        bool stamped = false;
        if (in.chain_stamp != nullptr && in.chain_write_sec != nullptr) {
            tail_local_handle_bit = bw.BitPosition();
            stamped = TryWriteStampedHandleStream(bw, data, ms_start, sec, *in.chain_write_sec,
                                                  version, dst_version, type_code,
                                                  *in.chain_stamp, &hs_why);
            if (!stamped) {
                diags.Info("帧重编码: 链戳记槽序未过，回退旧转写（h=0x" + Hex64(own_handle) +
                           "，t=" + std::to_string(type_code) + "）：" + hs_why);
            }
        }
        if (!stamped) {
            std::int64_t tail_delta = delta_bits;
            std::int64_t cross_local_bit = tail_local_handle_bit;
            bool pad_one = TargetPadsWithOne(dst_version);

            const bool ml_axis = type_code == 0x216 && dst_version == DwgVersion::kAc1015 &&
                                 IsR2010Plus(version) && in.mleader_line_count > 0;
            if (ml_axis) {
                tail_local_handle_bit = bw.BitPosition();
                cross_local_bit = tail_local_handle_bit;
                if (!TranscodeEntityHandleStream(data, hs, static_cast<std::int64_t>(crc_pos) * 8,
                                                 sec, version, dst_version, type_code, bw,
                                                 &hs_why, in.mleader_line_count)) {
                    diags.Warn("帧重编码: MLeader 类型轴重排失败（h=0x" + Hex64(own_handle) +
                               "）：" + hs_why);
                    return false;
                }
                if (in.delta_bits_out != nullptr) *in.delta_bits_out = delta_bits;
                if (in.ac1021_tail_fix != nullptr) *in.ac1021_tail_fix = pad_one;
            } else if (!WriteCrossFamilyTailFromSource(
                    bw, data, ms_start, sec, version, dst_version, type_code, expect_geom_end,
                    static_cast<std::int64_t>(crc_pos) * 8, wrote_string_region, &tail_delta,
                    &cross_local_bit, &pad_one, &hs_why, in.mleader_line_count)) {
                diags.Warn("帧重编码: 句柄流跨档转写失败（h=0x" + Hex64(own_handle) +
                           "）：" + hs_why);
                return false;
            }
            delta_bits = tail_delta;

            if (dst_version == DwgVersion::kAc1021 && !IsR2007Plus(version)) {
                cross_local_bit = -1;
            }
            tail_local_handle_bit = cross_local_bit;
            if (in.delta_bits_out != nullptr) *in.delta_bits_out = delta_bits;
            if (in.ac1021_tail_fix != nullptr) *in.ac1021_tail_fix = pad_one;
        }
    }
    *local_handle_stream_bit = tail_local_handle_bit;

    return true;
}

}
