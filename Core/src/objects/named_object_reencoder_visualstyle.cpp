#include "named_object_reencoder_internal.hpp"

#include <cstdint>
#include <cstdlib>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"

#include "string_region_writer.hpp"

namespace dwg::core::objects {
namespace named_object_detail {

namespace {

bool WalkVisualStyleR2010Fields(std::span<const std::uint8_t> data, std::int64_t start,
                                std::int64_t hs, std::int64_t* out_end, std::string* why) {
    const auto fail = [why](const char* reason) {
        if (why != nullptr) *why = reason;
        return false;
    };
    try {
        io::BitReader br(data);
        br.SeekBits(start);
        br.SetStringMode(io::StringMode::kTu);
        const auto pair_bl = [&br] {
            (void)br.ReadBL();
            (void)br.ReadBS();
        };
        const auto pair_bs = [&br] {
            (void)br.ReadBS();
            (void)br.ReadBS();
        };
        const auto pair_bd = [&br] {
            (void)br.ReadBD();
            (void)br.ReadBS();
        };
        const auto pair_b = [&br] {
            (void)br.ReadB();
            (void)br.ReadBS();
        };
        const auto pair_cmc = [&br] {
            (void)br.ReadBS();
            (void)br.ReadBL();
            const std::int16_t flag = br.ReadRC();
            if (flag < 4) {
                if ((flag & 1) != 0) (void)br.ReadTV();
                if ((flag & 2) != 0) (void)br.ReadTV();
            }
            (void)br.ReadBS();
        };
        (void)br.ReadBL();
        (void)br.ReadBS();
        (void)br.ReadB();
        pair_bl();
        pair_bl();
        pair_bl();
        pair_bs();
        pair_bd();
        pair_bd();
        pair_cmc();
        pair_bl();
        pair_bl();
        pair_cmc();
        pair_cmc();
        pair_bl();
        pair_bl();
        pair_bd();
        pair_bl();
        pair_cmc();
        pair_bd();
        pair_bl();
        pair_bl();
        pair_bl();
        pair_cmc();
        pair_bl();
        pair_bl();
        pair_bl();
        pair_b();
        pair_bl();
        pair_bd();
        pair_bl();
        const std::int64_t end = br.BitPosition();
        if (end > hs) return fail("字段区走查越出帧界");
        *out_end = end;
    } catch (const io::BitStreamError& ex) {
        return fail(ex.what());
    }
    return true;
}

}

NamedObjectFrame ReencodeVisualStyleR2010Pair(std::span<const std::uint8_t> data,
                                             const FrameEnvelope& env, DwgVersion source,
                                             const format::TargetShape& dst) {
    ObjectHead head;
    std::string why;
    if (!TryParseObjectHead(data, env.body_bit, source, &head, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "公共头解不动（" + why + "）");
    const bool src2013 = static_cast<std::uint16_t>(source) >=
                         static_cast<std::uint16_t>(DwgVersion::kAc1027);
    if (src2013 == dst.r2013_plus)
        return CarryR2010Frame(data, env, source, dst);
    if (dst.r2013_plus) {

        std::int64_t area_start = env.hs;
        if (!TryLocateStringAreaStart(data, env.hs, head.body_start_bit, &area_start, &why))
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "集中串区解不动（" + why + "）");
        std::int64_t fields_end = 0;
        if (!WalkVisualStyleR2010Fields(data, head.body_start_bit, area_start, &fields_end, &why))
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "VISUALSTYLE R2010+ 字段区解不动（" + why + "）");
        if (fields_end != area_start)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "AC1024 字段末位未恰落串区起点（形制不符）");
        std::string desc;
        std::int64_t desc_end = 0;
        try {
            io::BitReader sr(data);
            sr.SeekBits(area_start);
            sr.SetStringMode(io::StringMode::kTu);
            desc = sr.ReadTV();
            desc_end = sr.BitPosition();
        } catch (const io::BitStreamError& ex) {
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          std::string("VISUALSTYLE 串页脚解不动（") + ex.what() + "）");
        }

        if (desc_end + 17 != env.hs)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "VISUALSTYLE 串页脚不闭合（末位未落句柄流起点）");
        if (desc.empty() || desc.size() > 255)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "VISUALSTYLE desc 长度非法=" + std::to_string(desc.size()));
        HandleStreamHead hs_head;
        std::vector<io::HandleReference> rest;
        std::int64_t hs_src_end = env.hs;
        try {
            io::BitReader hb(data);
            hb.SeekBits(env.hs);
            ReadHandleStreamHead(hb, source, head, &hs_head);
            ReadHandleStreamRest(hb, (env.frame_end - 2) * 8, &rest, &hs_src_end);
        } catch (const io::BitStreamError& ex) {
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          std::string("句柄流解不动（") + ex.what() + "）");
        }

        io::BitWriter body;
        BeginBody(body, env.raw_type_code, dst.version);

        ObjectHead head_out = head;
        if (source == DwgVersion::kAc1024 && dst.r2013_plus &&
            std::getenv("DWG_VS509_KEEP_XDIC") == nullptr)
            head_out.is_xdic_missing = true;
        WriteObjectHead(body, data, head_out, source, dst);
        body.CopyBitsFrom(data, head.body_start_bit, fields_end - head.body_start_bit);
        WriteVisualStyleR2013bBlock(body, desc);
        const StringRegionWrite region = EmitStringRegion(body, {desc, kVisualStyleStrokes});
        if (region.hs_local < 0)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "串区重发不可表达（位长越界）");
        WriteHandleStreamHead(body, hs_head, head_out, dst);
        for (const auto& r : rest) body.WriteHandleRef(r.code, r.value);
        CopyTailPadding(body, data, hs_src_end, env, source == dst.version);

        std::string check_why;
        std::vector<std::uint8_t> bytes =
            AssembleFrameChecked(body, region, dst.version, &check_why);
        if (bytes.empty())
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "装壳自证失败（" + check_why + "）");
        NamedObjectFrame out;
        out.status = NamedObjectStatus::kReencoded;
        out.bytes = std::move(bytes);
        out.raw_type_code = env.raw_type_code;
        out.canonical_type_code = env.canonical_type_code;
        out.own_handle = head.own.value;
        return out;
    }

    std::int64_t area_start = env.hs;
    if (!TryLocateStringAreaStart(data, env.hs, head.body_start_bit, &area_start, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "集中串区解不动（" + why + "）");
    {
        io::BitReader hb(data);
        hb.SeekBits(env.hs - 1);
        if (!hb.ReadB())
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "VISUALSTYLE 帧无串页脚（has_strings=0）");
    }
    std::int64_t fields_end = 0;
    if (!WalkVisualStyleR2010Fields(data, head.body_start_bit, area_start, &fields_end, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "VISUALSTYLE R2010+ 字段区解不动（" + why + "）");
    std::int64_t desc_end = 0;
    std::int64_t strokes_end = 0;
    try {
        io::BitReader sr(data);
        sr.SeekBits(area_start);
        sr.SetStringMode(io::StringMode::kTu);
        (void)sr.ReadTV();
        desc_end = sr.BitPosition();
        (void)sr.ReadTV();
        strokes_end = sr.BitPosition();
    } catch (const io::BitStreamError& ex) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      std::string("VISUALSTYLE 串页脚解不动（") + ex.what() + "）");
    }

    if (strokes_end + 17 != env.hs || desc_end > strokes_end)
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "VISUALSTYLE 串页脚不闭合（末位未落句柄流起点）");

    HandleStreamHead hs_head;
    std::vector<io::HandleReference> rest;
    std::int64_t hs_src_end = env.hs;
    try {
        io::BitReader hb(data);
        hb.SeekBits(env.hs);
        ReadHandleStreamHead(hb, source, head, &hs_head);
        ReadHandleStreamRest(hb, (env.frame_end - 2) * 8, &rest, &hs_src_end);
    } catch (const io::BitStreamError& ex) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      std::string("句柄流解不动（") + ex.what() + "）");
    }

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);
    body.CopyBitsFrom(data, head.body_start_bit, fields_end - head.body_start_bit);
    body.CopyBitsFrom(data, area_start, desc_end - area_start);
    body.WriteRS(static_cast<std::uint16_t>(desc_end - area_start));
    body.WriteB(true);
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

NamedObjectFrame ReencodeVisualStyleFrame(std::span<const std::uint8_t> data,
                                          const FrameEnvelope& env, DwgVersion source,
                                          const format::TargetShape& dst) {
    ObjectHead head;
    std::string why;
    if (!TryParseObjectHead(data, env.body_bit, source, &head, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "公共头解不动（" + why + "）");
    if (IsR2007Plus(source) || dst.r2007_plus) {

        return ReencodeVisualStyleViaStringRegion(data, env, source, dst);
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
                throw io::BitStreamError("VISUALSTYLE 色索引越界=" + std::to_string(c.index));
            cmcs.push_back(c);
        };
        (void)br.ReadTV();
        (void)br.ReadBL();
        (void)br.ReadBL();
        (void)br.ReadBL();
        (void)br.ReadBL();
        (void)br.ReadBD();
        (void)br.ReadBD();
        cmc();
        (void)br.ReadBL();
        (void)br.ReadBL();
        (void)br.ReadBL();
        cmc();
        cmc();
        (void)br.ReadBL();
        (void)br.ReadBD();
        (void)br.ReadBL();
        cmc();
        (void)br.ReadBD();
        (void)br.ReadBS();
        (void)br.ReadBS();
        (void)br.ReadBL();
        cmc();
        (void)br.ReadBS();
        (void)br.ReadRC();
        (void)br.ReadBS();
        (void)br.ReadB();
        (void)br.ReadBS();
        (void)br.ReadBS();
        (void)br.ReadBL();
        (void)br.ReadBL();
        (void)br.ReadBL();
        (void)br.ReadB();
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
    if (!ReadHandleStreamTail(data, env.hs, source, head, 0, &hs_head, &trailing, &hs_src_end,
                              &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head, why);

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);
    if (!EmitFamilyData(body, data, head.body_start_bit, env.hs, cmcs, src_bare, dst_bare, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head, why);
    const std::int64_t hs_local = body.BitPosition();
    WriteHandleStreamHead(body, hs_head, head, dst);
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
