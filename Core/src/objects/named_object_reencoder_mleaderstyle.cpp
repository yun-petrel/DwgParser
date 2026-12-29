#include "named_object_reencoder_internal.hpp"

#include <string>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"

namespace dwg::core::objects {
namespace named_object_detail {

NamedObjectFrame ReencodeMLeaderStyleFrame(std::span<const std::uint8_t> data,
                                           const FrameEnvelope& env, DwgVersion source,
                                           const format::TargetShape& dst) {
    ObjectHead head;
    std::string why;
    if (!TryParseObjectHead(data, env.body_bit, source, &head, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "公共头解不动（" + why + "）");
    if (IsR2007Plus(source) || dst.r2007_plus) {
        if (source == dst.version)
            return IdentityFrame(data, env, env.raw_type_code, env.canonical_type_code,
                                 head.own.value);

        return ReencodeMLeaderStyleCrossR2007(data, env, source, dst, head);
    }
    const bool src_bare = source == DwgVersion::kAc1015;
    const bool dst_bare = dst.version == DwgVersion::kAc1015;
    std::vector<CmcSlot> cmcs;
    try {
        io::BitReader br(data);
        br.SeekBits(head.body_start_bit);
        auto cmc = [&] {
            CmcSlot c = ReadCmcSlot(br, src_bare);
            if (src_bare && (c.index < 0 || c.index > 257))
                throw io::BitStreamError("MLEADERSTYLE 色索引越界=" + std::to_string(c.index));
            cmcs.push_back(c);
        };
        (void)br.ReadBS();
        (void)br.ReadBS();
        (void)br.ReadBS();
        (void)br.ReadBL();
        (void)br.ReadBD();
        (void)br.ReadBD();
        (void)br.ReadBS();
        cmc();
        (void)br.ReadBL();
        (void)br.ReadB();
        (void)br.ReadBD();
        (void)br.ReadB();
        (void)br.ReadBD();
        (void)br.ReadTV();
        (void)br.ReadBD();
        (void)br.ReadTV();
        (void)br.ReadBS();
        (void)br.ReadBS();
        (void)br.ReadBS();
        (void)br.ReadBS();
        cmc();
        (void)br.ReadBD();
        (void)br.ReadB();
        (void)br.ReadB();
        (void)br.ReadBD();
        cmc();
        (void)br.ReadBD();
        (void)br.ReadBD();
        (void)br.ReadBD();
        (void)br.ReadB();
        (void)br.ReadBD();
        (void)br.ReadB();
        (void)br.ReadBS();
        (void)br.ReadBD();
        (void)br.ReadB();
        (void)br.ReadB();
        (void)br.ReadBD();
        if (br.BitPosition() != env.hs)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "数据区停点不闭合（末位未落句柄流起点）");
    } catch (const io::BitStreamError& ex) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      std::string("数据区解不动（") + ex.what() + "）");
    }

    HandleStreamHead hs_head;
    std::vector<io::HandleReference> trailing;
    std::int64_t hs_src_end = env.hs;
    if (!ReadHandleStreamTail(data, env.hs, source, head, 4, &hs_head, &trailing, &hs_src_end,
                              &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head, why);

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);
    if (!EmitFamilyData(body, data, head.body_start_bit, env.hs, cmcs, src_bare, dst_bare, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head, why);
    const std::int64_t hs_local = body.BitPosition();
    WriteHandleStreamHead(body, hs_head, head, dst);
    for (const auto& r : trailing) body.WriteHandleRef(r.code, r.value);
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
