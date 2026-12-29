#include "named_object_reencoder_internal.hpp"

#include <string>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"

namespace dwg::core::objects {
namespace named_object_detail {
namespace {

constexpr std::int32_t kMaxSortEntries = 50000;

}

NamedObjectFrame ReencodeSortentsTableFrame(std::span<const std::uint8_t> data,
                                            const FrameEnvelope& env, DwgVersion source,
                                            const format::TargetShape& dst) {
    ObjectHead head;
    std::string why;
    if (!TryParseObjectHead(data, env.body_bit, source, &head, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "公共头解不动（" + why + "）");

    const bool src_r2007 = IsR2007Plus(source);
    std::int64_t field_end = 0;
    std::int32_t num_ents = 0;
    bool src_has_strings = false;
    try {
        io::BitReader br(data);
        br.SeekBits(head.body_start_bit);
        num_ents = br.ReadBL();
        if (num_ents < 0 || num_ents > kMaxSortEntries)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "num_ents 越界=" + std::to_string(num_ents));
        for (std::int32_t i = 0; i < num_ents; ++i) (void)br.ReadHandle();
        if (src_r2007) {
            src_has_strings = br.ReadB();
            if (src_has_strings)
                return Refuse(env.raw_type_code, env.canonical_type_code, head,
                              "R2007+ has_strings=1（集中串区位形未定谱，本刀不搬，宁拒不猜）");
        }
        field_end = br.BitPosition();
        if (field_end != env.hs)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "数据区停点不闭合（差 " + std::to_string(field_end - env.hs) + " 位）");
    } catch (const io::BitStreamError& ex) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      std::string("族字段解不动（") + ex.what() + "）");
    }

    io::BitReader hb(data);
    hb.SeekBits(env.hs);
    HandleStreamHead hs_head;
    std::vector<io::HandleReference> rest;
    std::int64_t hs_src_end = env.hs;
    try {
        ReadHandleStreamHead(hb, source, head, &hs_head);
        ReadHandleStreamRest(hb, (env.frame_end - 2) * 8, &rest, &hs_src_end);
    } catch (const io::BitStreamError& ex) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      std::string("句柄流解不动（") + ex.what() + "）");
    }

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);

    WriteObjectHead(body, data, head, source, dst);

    const std::int64_t copy_end = field_end - (src_r2007 ? 1 : 0);
    if (copy_end < head.body_start_bit)
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "数据区场长不足（has_strings 位越界）");
    body.CopyBitsFrom(data, head.body_start_bit, copy_end - head.body_start_bit);
    if (dst.r2007_plus) body.WriteB(false);
    const std::int64_t hs_local = body.BitPosition();
    WriteHandleStreamHead(body, hs_head, head, dst);
    for (const auto& r : rest) body.WriteHandleRef(r.code, r.value);

    CopyTailPadding(body, data, hs_src_end, env, source == dst.version);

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
