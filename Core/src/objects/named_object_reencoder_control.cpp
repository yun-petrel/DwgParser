#include "named_object_reencoder_internal.hpp"

#include <string>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"

namespace dwg::core::objects {
namespace named_object_detail {

NamedObjectFrame ReencodeControlFrame(std::span<const std::uint8_t> data,
                                     const FrameEnvelope& env, DwgVersion source,
                                     const format::TargetShape& dst) {
    ObjectHead head;
    std::string why;
    if (!TryParseObjectHead(data, env.body_bit, source, &head, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "公共头解不动（" + why + "）");
    io::BitReader br(data);
    br.SeekBits(head.body_start_bit);
    const std::int32_t num_entries = br.ReadBL();
    if (num_entries < 0 || num_entries > kMaxControlEntries)
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "num_entries 越界=" + std::to_string(num_entries));
    std::int32_t more = -1;
    const bool is_dimstyle_control = env.canonical_type_code == 0x44;
    if (is_dimstyle_control) more = br.ReadRC();
    bool has_strings = false;
    if (IsR2007Plus(source)) has_strings = br.ReadB();
    if (br.BitPosition() != env.hs)
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "数据区停点不闭合（末位未落句柄流起点）");
    if (has_strings)
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "控制帧带集中串区（本刀不搬串区）");

    io::BitReader hb(data);
    hb.SeekBits(env.hs);
    HandleStreamHead hs_head;
    std::vector<io::HandleReference> entries;
    std::vector<io::HandleReference> extras;
    std::int64_t hs_src_end = env.hs;
    try {
        ReadHandleStreamHead(hb, source, head, &hs_head);
        entries.reserve(static_cast<std::size_t>(num_entries));
        for (std::int32_t i = 0; i < num_entries; ++i) entries.push_back(hb.ReadHandle());
        int trailing = 0;
        switch (env.canonical_type_code) {
            case 0x44: trailing = more > 0 ? more : 0; break;
            case 0x38: trailing = 2; break;
            case 0x30: trailing = 2; break;
            default: break;
        }
        const std::int64_t crc_bit = (env.frame_end - 2) * 8;
        for (int i = 0; i < trailing && hb.BitPosition() < crc_bit; ++i)
            extras.push_back(hb.ReadHandle());
        hs_src_end = hb.BitPosition();
    } catch (const io::BitStreamError& ex) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      std::string("句柄流解不动（") + ex.what() + "）");
    }

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);
    body.WriteBL(static_cast<std::uint32_t>(num_entries));
    if (is_dimstyle_control) body.WriteRC(static_cast<std::uint8_t>(std::max<std::int32_t>(more, 0)));
    if (dst.r2007_plus) body.WriteB(has_strings);
    const std::int64_t hs_local = body.BitPosition();
    WriteHandleStreamHead(body, hs_head, head, dst);
    for (const auto& e : entries) body.WriteHandleRef(e.code, e.value);
    for (const auto& e : extras) body.WriteHandleRef(e.code, e.value);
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
