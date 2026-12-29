#include <cstdint>
#include <string>
#include <vector>

#include "dwg/core/compat/gbk.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"

#include "named_object_reencoder_internal.hpp"
#include "string_region_writer.hpp"
#include "tv_codepage.hpp"

namespace dwg::core::objects {
namespace named_object_detail {

namespace {

constexpr std::int64_t kMaxPathChars = 8192;

}

NamedObjectFrame ReencodeImageDefToPre2007(std::span<const std::uint8_t> data,
                                           const FrameEnvelope& env, DwgVersion source,
                                           const format::TargetShape& dst,
                                           const ObjectHead& head) {
    const auto refuse = [&](const std::string& reason) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head, reason);
    };
    if (!(IsR2010Plus(source) && !dst.r2007_plus)) return NamedObjectFrame{};

    StringRegionSpan span;
    std::string why;
    if (!TryReadStringRegionSpan(data, env.hs, &span, &why))
        return refuse("IMAGEDEF 串区定位失败（" + why + "）");
    if (span.has_strings && (span.stream_start < 0 || span.footer_start < 0))
        return refuse("IMAGEDEF 源帧串区定位不闭合");

    std::int64_t image_size_end = 0;
    std::int64_t scalar_end = 0;
    std::string path;
    try {
        io::BitReader br(data);
        br.SeekBits(head.body_start_bit);
        (void)br.ReadBL();
        (void)br.ReadRD();
        (void)br.ReadRD();
        image_size_end = br.BitPosition();
        (void)br.ReadB();
        (void)br.ReadRC();
        (void)br.ReadRD();
        (void)br.ReadRD();
        scalar_end = br.BitPosition();
    } catch (const io::BitStreamError& ex) {
        return refuse(std::string("IMAGEDEF 数据区解不动（") + ex.what() + "）");
    }
    const std::int64_t scalar_limit = span.has_strings ? span.stream_start : env.hs;
    if (scalar_end != scalar_limit)
        return refuse("IMAGEDEF 标量停点未落串区起点（Δ=" +
                      std::to_string(scalar_end - scalar_limit) + " 位）");

    std::vector<std::string> paths;
    std::int64_t tu_end = span.stream_start;
    if (span.has_strings) {
        if (!ReadTuStrings(data, span.stream_start, span.footer_start, 1, &paths, &tu_end, &why))
            return refuse("IMAGEDEF file_path TU 读失败（" + why + "）");
        if (paths.size() != 1 || tu_end != span.footer_start)
            return refuse("IMAGEDEF 串区未恰好解释完（TU 末位 != footer_start）");
        path = paths[0];
    }
    if (path.size() > static_cast<std::size_t>(kMaxPathChars))
        return refuse("IMAGEDEF 路径超出长度域");
    {
        const auto bytes = EncodeCodepageBytes(path, nullptr);
        std::string back;
        if (!compat::TryDecodeGbk(bytes, back) || back != path)
            return refuse("IMAGEDEF file_path 非 GBK 可编码（往返不闭合）");
    }

    HandleStreamHead hs_head;
    std::vector<io::HandleReference> rest;
    std::int64_t hs_src_end = env.hs;
    try {
        io::BitReader hb(data);
        hb.SeekBits(env.hs);
        ReadHandleStreamHead(hb, source, head, &hs_head);
        ReadHandleStreamRest(hb, (env.frame_end - 2) * 8, &rest, &hs_src_end);
    } catch (const io::BitStreamError& ex) {
        return refuse(std::string("IMAGEDEF 句柄流解不动（") + ex.what() + "）");
    }
    (void)hs_src_end;
    if (hs_head.reactors.size() != 1 || !rest.empty() || hs_head.has_xdic_slot)
        return refuse("IMAGEDEF 句柄流形不符（reactors!=1 / rest 非空 / xdic 槽异常）");

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);
    body.CopyBitsFrom(data, head.body_start_bit, image_size_end - head.body_start_bit);
    WriteTvCodepage(body, path, !path.empty(), nullptr);
    body.CopyBitsFrom(data, image_size_end, scalar_end - image_size_end);
    const std::int64_t hs_local = body.BitPosition();

    const std::uint64_t own = head.own.value;
    const std::uint64_t owner_abs = hs_head.owner.Resolve(own);
    const std::uint64_t owner_rel = owner_abs >= own ? owner_abs - own : own - owner_abs;
    body.WriteHandleRef(12, owner_rel);
    for (const auto& r : hs_head.reactors) body.WriteHandleRef(r.code, r.value);
    if (dst.version == DwgVersion::kAc1015) {
        body.WriteHandleRef(3, 0);
    } else if (hs_head.has_xdic_slot) {
        body.WriteHandleRef(hs_head.xdic.code, hs_head.xdic.value);
    }
    const int pad = static_cast<int>((8 - (body.BitPosition() & 7)) & 7);
    for (int i = 0; i < pad; ++i) body.WriteB(true);

    NamedObjectFrame out;
    out.status = NamedObjectStatus::kReencoded;
    out.bytes = AssembleFrame(body, hs_local, dst.version);
    out.raw_type_code = env.raw_type_code;
    out.canonical_type_code = env.canonical_type_code;
    out.own_handle = head.own.value;
    return out;
}

}
}
