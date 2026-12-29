#include "entity_frame_reencoder_companion.hpp"

#include <cstdio>
#include <string>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/entity_common_section.hpp"
#include "dwg/core/objects/table_companion_codec.hpp"

#include "named_object_reencoder_internal.hpp"
#include "table_geometry_codec_detail.hpp"

namespace dwg::core::objects {
namespace {

constexpr std::int16_t kTypeTableContent = 531;
constexpr std::int16_t kTypeTableGeometry = 532;

std::string Hex64(std::uint64_t v) {
    static const char* kDigits = "0123456789ABCDEF";
    std::string s = "0x";
    for (int i = 15; i >= 0; --i) s.push_back(kDigits[(v >> (i * 4)) & 0xF]);
    return s;
}

GeometryEditStatus ApplyEdit(const GeometryEditMap* edits, std::uint64_t handle,
                             std::int16_t type_code, const GeometryEditView& view,
                             std::string* why) {
    if (edits == nullptr) return GeometryEditStatus::kNone;
    const auto it = edits->find(handle);
    if (it == edits->end()) return GeometryEditStatus::kNone;
    return it->second(type_code, view, why);
}

GeometryEditStatus ApplyEditUnviewed(const GeometryEditMap* edits, std::uint64_t handle,
                                     std::int16_t type_code, std::string* why) {
    return ApplyEdit(edits, handle, type_code, GeometryEditView{}, why);
}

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

std::optional<ReencodedFrame> ReencodeCompanionFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, std::size_t ms_consumed,
    std::size_t umc_len, std::uint32_t ms_size, std::uint64_t frame_end,
    DwgVersion version, DwgVersion dst_version, std::int16_t raw_type_code,
    std::int16_t type_code, const GeometryEditMap* edits, Diagnostics& diags) {

    std::uint32_t rl_bitsize = 0;
    std::int64_t head_start = 0;
    try {
        io::BitReader th(data, 0);
        th.SeekBits(static_cast<std::int64_t>(ms_start + ms_consumed + umc_len) * 8);
        if (IsR2010Plus(version)) {
            (void)th.ReadBOT();
        } else {
            (void)th.ReadBS();
            rl_bitsize = static_cast<std::uint32_t>(th.ReadRL());
        }
        head_start = th.BitPosition();
    } catch (const io::BitStreamError&) {
        diags.Warn("帧重编码: 伴生帧头不可读（t=" + std::to_string(type_code) + "）");
        return std::nullopt;
    }

    EntityCommonSection sec{};
    sec.ms_consumed = static_cast<std::uint32_t>(ms_consumed);
    sec.ms_size = ms_size;
    sec.r2010_umc_len = static_cast<std::uint32_t>(umc_len);
    sec.bitsize = rl_bitsize;
    const std::int64_t hs = EntityHandleStreamStartBit(data, ms_start, sec, version);
    const std::int64_t frame_base = static_cast<std::int64_t>(ms_start) * 8;
    const std::uint64_t crc_pos = frame_end - 2;
    if (hs <= head_start || hs > static_cast<std::int64_t>(crc_pos) * 8) {
        diags.Warn("帧重编码: 伴生帧锚不可定位（t=" + std::to_string(type_code) + "）");
        return std::nullopt;
    }

    io::BitReader hh(data, 0);
    hh.SeekBits(head_start);
    std::uint64_t own_handle = 0;
    try {
        own_handle = hh.ReadHandle().value;
        for (int guard = 0; guard < 4096; ++guard) {
            const std::int16_t size = hh.ReadBS();
            if (size <= 0) break;
            (void)hh.ReadHandle();
            for (std::int16_t i = 0; i < size; ++i) (void)hh.ReadRC();
        }
        if (hh.ReadBL() > 100000) throw io::BitStreamError("伴生头 reactors 越界");
        if (IsR2004Plus(version)) (void)hh.ReadB();
        if (static_cast<std::uint16_t>(version) >=
            static_cast<std::uint16_t>(DwgVersion::kAc1027))
            (void)hh.ReadB();
    } catch (const io::BitStreamError&) {
        diags.Warn("帧重编码: 伴生头解不动（t=" + std::to_string(type_code) + "）");
        return std::nullopt;
    }
    const std::int64_t head_end = hh.BitPosition();

    if (version != dst_version) {

        const bool src_r2013_plus = static_cast<std::uint16_t>(version) >=
                                    static_cast<std::uint16_t>(DwgVersion::kAc1027);
        ObjectHead obj_head;
        std::string why;
        if (!TryParseObjectHead(data, head_start, version, &obj_head, &why)) {
            diags.Warn("帧重编码: 伴生公共头跨档解不动（" + why + "）");
            return std::nullopt;
        }
        if (edits != nullptr && edits->find(obj_head.own.value) != edits->end()) {
            diags.Warn("帧重编码: 伴生跨档暂不支持同帧编辑（h=0x" +
                       Hex64(obj_head.own.value) + "）");
            return std::nullopt;
        }
        named_object_detail::HandleStreamHead hs_head;
        std::vector<io::HandleReference> rest;
        std::int64_t hs_src_end = hs;
        try {
            io::BitReader hb(data, 0);
            hb.SeekBits(hs);
            named_object_detail::ReadHandleStreamHead(hb, version, obj_head, &hs_head);
            named_object_detail::ReadHandleStreamRest(
                hb, static_cast<std::int64_t>(crc_pos) * 8, &rest, &hs_src_end);
        } catch (const io::BitStreamError& ex) {
            diags.Warn("帧重编码: 伴生句柄流跨档解不动（" + std::string(ex.what()) + "）");
            return std::nullopt;
        }
        const format::TargetShape dst_shape = format::TargetShape::ForVersion(dst_version);
        io::BitWriter body;
        named_object_detail::BeginBody(body, raw_type_code, dst_version);
        WriteObjectHead(body, data, obj_head, version, dst_shape);

        io::BitReader gr(data, 0);
        gr.SeekBits(head_end);
        io::BitReader cstring{data};
        if (type_code == kTypeTableContent && IsR2007Plus(version)) {
            StringFooterInfo footer;
            if (TryLocateStringFooter(data, hs, &footer)) {
                cstring.SeekBits(footer.stream_start);
                cstring.SetStringMode(io::StringMode::kTu);
                gr.AttachStringStream(&cstring);
            }
        }
        if (type_code == kTypeTableContent) {
            TableContentCompanionValue g;
            if (!TryParseTableContentFrame(gr, version, hs, &g)) {
                diags.Warn("帧重编码: 伴生 531 几何区跨档解析失败");
                return std::nullopt;
            }
            std::int64_t strings_bits = 0;

            if (!IsR2007Plus(version) && IsR2007Plus(dst_version)) g.has_string_region = true;
            WriteTableContentFrame(body, dst_version, g, &strings_bits);

            if (IsR2007Plus(dst_version) && g.has_string_region) {
                table_detail::WriteStringStreamSize(body,
                                                    static_cast<std::uint32_t>(strings_bits));
                body.WriteB(true);
            }
        } else {
            TableGeometryCompanionValue g;
            if (!TryParseTableGeometryFrame(gr, version, &g)) {
                diags.Warn("帧重编码: 伴生 532 几何区跨档解析失败");
                return std::nullopt;
            }
            WriteTableGeometryFrame(body, dst_version, g);
        }
        const std::int64_t hs_local = body.BitPosition();

        const bool dst_keeps_src_handles =
            dst_version == DwgVersion::kAc1021 ||
            dst_version == DwgVersion::kAc1024 ||
            static_cast<std::uint16_t>(dst_version) >=
                static_cast<std::uint16_t>(DwgVersion::kAc1027);

        const bool src_copy_ok =
            src_r2013_plus || dst_version == DwgVersion::kAc1021;
        const bool copy_src_handles =
            (type_code == kTypeTableContent || type_code == kTypeTableGeometry) && src_copy_ok &&
            dst_keeps_src_handles;
        if (copy_src_handles) {
            body.CopyBitsFrom(data, hs, static_cast<std::int64_t>(crc_pos) * 8 - hs);
        } else if (
            (type_code == kTypeTableContent || type_code == kTypeTableGeometry) &&
            !IsR2007Plus(dst_version) && src_r2013_plus) {

            io::HandleReference layer_ref{10, 0};
            bool layer_found = false;
            for (const auto& r : rest) {
                if (r.value != 0) {
                    layer_ref.value = r.value;
                    layer_found = true;
                    break;
                }
            }
            body.WriteHandleRef(layer_ref.code, layer_ref.value);
            for (int i = 0; i < 6; ++i) body.WriteHandleRef(4, 0);
            bool first = true;
            for (const auto& r : rest) {
                if (r.value == 0) continue;
                if (first && layer_found) {
                    first = false;
                    continue;
                }

                body.WriteHandleRef(r.code, r.value);
            }
            body.AlignByte();
        } else {
            named_object_detail::WriteHandleStreamHead(body, hs_head, obj_head, dst_shape);
            for (const auto& r : rest) body.WriteHandleRef(r.code, r.value);
        }
        ReencodedFrame out;
        out.bytes = named_object_detail::AssembleFrame(body, hs_local, dst_version);
        out.in_scope = true;
        out.type_code = type_code;
        (void)hs_src_end;
        return out;
    }

    io::BitReader gr(data, 0);
    gr.SeekBits(head_end);
    io::BitReader cstring{data};
    std::int64_t expect_geom_end = hs;
    bool has_string_region = false;
    if (type_code == kTypeTableContent && IsR2007Plus(version)) {
        StringFooterInfo footer;
        if (TryLocateStringFooter(data, hs, &footer)) {
            cstring.SeekBits(footer.stream_start);
            cstring.SetStringMode(io::StringMode::kTu);
            gr.AttachStringStream(&cstring);
            has_string_region = true;
            expect_geom_end = footer.stream_start + footer.data_size;
        }
    }

    io::BitWriter w;

    w.CopyBitsFrom(data, frame_base, head_end - frame_base);
    bool geometry_reencoded = false;
    bool edited = false;
    std::string why;
    if (type_code == kTypeTableContent) {
        TableContentCompanionValue g;
        if (!TryParseTableContentFrame(gr, version, hs, &g)) {
            diags.Warn("帧重编码: 几何区 codec 解析失败（t=TABLECONTENT）");
            return std::nullopt;
        }
        const auto st = ApplyEditUnviewed(edits, own_handle, type_code, &why);
        if (st == GeometryEditStatus::kRejected) {
            diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) + "，t=TABLECONTENT）： " +
                       why);
            return std::nullopt;
        }
        WriteTableContentFrame(w, version, g);
        geometry_reencoded = true;
        edited = st == GeometryEditStatus::kApplied;
    } else {
        TableGeometryCompanionValue g;
        if (!TryParseTableGeometryFrame(gr, version, &g)) {
            diags.Warn("帧重编码: 几何区 codec 解析失败（t=TABLEGEOMETRY）");
            return std::nullopt;
        }
        const auto st = ApplyEditUnviewed(edits, own_handle, type_code, &why);
        if (st == GeometryEditStatus::kRejected) {
            diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) + "，t=TABLEGEOMETRY）： " +
                       why);
            return std::nullopt;
        }
        WriteTableGeometryFrame(w, version, g);
        geometry_reencoded = true;
        edited = st == GeometryEditStatus::kApplied;
    }

    const std::int64_t geom_end = frame_base + w.BitPosition();
    const bool end_ok = type_code == kTypeTableContent && !has_string_region
                            ? hs - geom_end >= 0 && hs - geom_end <= 64
                            : geom_end == expect_geom_end;
    if (!end_ok) {
        diags.Warn("帧重编码: 几何区重发未落几何末（写=" + std::to_string(geom_end) +
                   " 期望=" + std::to_string(expect_geom_end) +
                   "，t=" + std::to_string(type_code) + "）");
        return std::nullopt;
    }

    const std::int64_t tail_bits = static_cast<std::int64_t>(crc_pos) * 8 - geom_end;
    if (tail_bits < 0) {
        diags.Warn("帧重编码: 几何区越过 CRC 边界");
        return std::nullopt;
    }
    w.CopyBitsFrom(data, geom_end, tail_bits);

    if (frame_base + w.BitPosition() != static_cast<std::int64_t>(crc_pos) * 8) {
        diags.Warn("帧重编码: 写出游标未落 CRC 边界");
        return std::nullopt;
    }
    w.WriteCrc16DwgFrom(0);
    auto bytes = w.Take();
    if (bytes.size() != frame_end - ms_start) {
        diags.Warn("帧重编码: 重发帧长不等（写=" + std::to_string(bytes.size()) + " 源=" +
                   std::to_string(frame_end - ms_start) + "，t=" + std::to_string(type_code) +
                   "）");
        return std::nullopt;
    }
    ReencodedFrame out;
    out.bytes = std::move(bytes);
    out.geometry_reencoded = geometry_reencoded;
    out.edited = edited;
    out.handle = own_handle;
    out.in_scope = true;
    out.type_code = type_code;
    return out;
}

}
