#include "named_object_reencoder_internal.hpp"

#include <cstdint>
#include <string>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"

#include "string_region_writer.hpp"

namespace dwg::core::objects {
namespace named_object_detail {

namespace {

constexpr std::int64_t kMaxPathChars = 8192;

}

NamedObjectFrame ReencodeImageDefCrossR2007(std::span<const std::uint8_t> data,
                                            const FrameEnvelope& env, DwgVersion source,
                                            const format::TargetShape& dst,
                                            const ObjectHead& head) {
    const auto refuse = [&](const std::string& reason) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head, reason);
    };
    if (IsR2007Plus(source) || !dst.r2007_plus) return NamedObjectFrame{};

    std::int64_t path_start = 0;
    std::int64_t path_end = 0;
    std::int64_t scalar_end = 0;
    std::string path;
    try {
        io::BitReader br(data);
        br.SeekBits(head.body_start_bit);
        (void)br.ReadBL();
        (void)br.ReadRD();
        (void)br.ReadRD();
        path_start = br.BitPosition();
        path = br.ReadTV();
        path_end = br.BitPosition();
        if (path.size() > static_cast<std::size_t>(kMaxPathChars))
            return refuse("IMAGEDEF 路径超出长度域");
        (void)br.ReadB();
        (void)br.ReadRC();
        (void)br.ReadRD();
        (void)br.ReadRD();
        scalar_end = br.BitPosition();
    } catch (const io::BitStreamError& ex) {
        return refuse(std::string("IMAGEDEF 数据区解不动（") + ex.what() + "）");
    }
    if (scalar_end != env.hs)
        return refuse("IMAGEDEF 数据区停点未落句柄流起点（Δ=" +
                      std::to_string(scalar_end - env.hs) + " 位）");
    if (!TuCentralFits(path)) return refuse("IMAGEDEF 路径超出 TU 长度域");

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

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);
    if (path_start > head.body_start_bit)
        body.CopyBitsFrom(data, head.body_start_bit, path_start - head.body_start_bit);
    if (scalar_end > path_end) body.CopyBitsFrom(data, path_end, scalar_end - path_end);

    const StringRegionWrite region = EmitStringRegion(body, std::vector<std::string>{path});
    if (region.hs_local < 0) return refuse("串区重发不可表达（位长越界）");
    WriteHandleStreamHead(body, hs_head, head, dst);
    for (const auto& ref : rest) body.WriteHandleRef(ref.code, ref.value);
    CopyTailPadding(body, data, hs_src_end, env, source == dst.version);

    std::string check_why;
    std::vector<std::uint8_t> bytes = AssembleFrameChecked(body, region, dst.version, &check_why);
    if (bytes.empty()) return refuse("装壳自证失败（" + check_why + "）");

    NamedObjectFrame out;
    out.status = NamedObjectStatus::kReencoded;
    out.bytes = std::move(bytes);
    out.raw_type_code = env.raw_type_code;
    out.canonical_type_code = env.canonical_type_code;
    out.own_handle = head.own.value;
    return out;
}

}
}
