#include "named_object_reencoder_internal.hpp"

#include <string>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "tv_codepage.hpp"

namespace dwg::core::objects {
namespace named_object_detail {

namespace {

std::size_t DecodeScaleUtf8Cp(const std::string& s, std::size_t i, std::uint32_t* cp) {
    const auto b0 = static_cast<std::uint8_t>(s[i]);
    auto need = [&](std::size_t n) {
        if (i + n > s.size()) return false;
        for (std::size_t k = 1; k <= n; ++k)
            if ((static_cast<std::uint8_t>(s[i + k]) & 0xC0) != 0x80) return false;
        return true;
    };
    if (b0 < 0x80) { *cp = b0; return 1; }
    if ((b0 & 0xE0) == 0xC0 && need(1)) {
        *cp = (static_cast<std::uint32_t>(b0 & 0x1F) << 6) |
              (static_cast<std::uint8_t>(s[i + 1]) & 0x3F);
        return 2;
    }
    if ((b0 & 0xF0) == 0xE0 && need(2)) {
        *cp = (static_cast<std::uint32_t>(b0 & 0x0F) << 12) |
              (static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[i + 1]) & 0x3F) << 6) |
              static_cast<std::uint8_t>(s[i + 2]) & 0x3F;
        return 3;
    }
    if ((b0 & 0xF8) == 0xF0 && need(3)) {
        *cp = (static_cast<std::uint32_t>(b0 & 0x07) << 18) |
              (static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[i + 1]) & 0x3F) << 12) |
              (static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[i + 2]) & 0x3F) << 6) |
              static_cast<std::uint8_t>(s[i + 3]) & 0x3F;
        return 4;
    }
    *cp = 0xFFFD;
    return 1;
}

void WriteScaleCentralTu(io::BitWriter& w, const std::string& name) {
    std::vector<std::uint16_t> units;
    for (std::size_t i = 0; i < name.size();) {
        std::uint32_t cp = 0;
        i += DecodeScaleUtf8Cp(name, i, &cp);
        if (cp >= 0x10000) {
            units.push_back(static_cast<std::uint16_t>(0xD800 + ((cp - 0x10000) >> 10)));
            units.push_back(static_cast<std::uint16_t>(0xDC00 + ((cp - 0x10000) & 0x3FF)));
        } else {
            units.push_back(static_cast<std::uint16_t>(cp));
        }
    }
    if (units.empty()) {
        w.WriteBS(0);
        return;
    }
    w.WriteBS(static_cast<std::int16_t>(units.size()));
    for (const auto unit : units) w.WriteRS(unit);
}

void WriteScaleStringStreamSize(io::BitWriter& w, std::uint32_t data_size) {
    if (data_size < 0x8000) {
        w.WriteRS(static_cast<std::uint16_t>(data_size));
        return;
    }
    w.WriteRS(static_cast<std::uint16_t>((data_size >> 15) & 0x7FFF));
    w.WriteRS(static_cast<std::uint16_t>((data_size & 0x7FFF) | 0x8000));
}

struct ScaleStringRegion {
    std::int64_t start = -1;
    std::string name;
};

bool TryReadScaleStringRegion(std::span<const std::uint8_t> data, std::int64_t hs,
                              std::int64_t body_start, ScaleStringRegion* out,
                              std::string* why) {
    try {
        io::BitReader foot(data);
        foot.SeekBits(hs - 1);
        if (!foot.ReadB()) {
            *why = "SCALE R2007+ 帧无集中串区（has_strings=0）";
            return false;
        }
        foot.SeekBits(hs - 17);
        std::uint32_t data_size = foot.ReadRS();
        int footer_bits = 17;
        if ((data_size & 0x8000) != 0) {
            foot.SeekBits(hs - 33);
            data_size = (data_size & 0x7FFFu) |
                        (static_cast<std::uint32_t>(foot.ReadRS()) << 15);
            footer_bits = 33;
        }
        const std::int64_t start = hs - footer_bits - static_cast<std::int64_t>(data_size);
        if (start <= body_start || start >= hs - footer_bits) {
            *why = "SCALE 串区页脚反推起点越界";
            return false;
        }
        io::BitReader sr(data);
        sr.SeekBits(start);
        sr.SetStringMode(io::StringMode::kTu);
        std::string name = sr.ReadTU();
        if (sr.BitPosition() != hs - footer_bits) {
            *why = "SCALE 集中 TU 串区未恰好解释完";
            return false;
        }
        out->start = start;
        out->name = std::move(name);
        return true;
    } catch (const io::BitStreamError& ex) {
        *why = std::string("SCALE 集中串区解不动（") + ex.what() + "）";
        return false;
    }
}

NamedObjectFrame ReencodeScaleStringRegion(std::span<const std::uint8_t> data,
                                           const FrameEnvelope& env, DwgVersion source,
                                           const format::TargetShape& dst,
                                           const ObjectHead& head) {
    std::string why;
    std::int16_t flag = 0;
    double paper_units = 0.0;
    double drawing_units = 0.0;
    bool is_unit_scale = false;
    std::string name;
    ScaleStringRegion region;
    try {
        io::BitReader br(data);
        br.SeekBits(head.body_start_bit);
        flag = br.ReadBS();
        if (IsR2007Plus(source)) {
            if (!TryReadScaleStringRegion(data, env.hs, head.body_start_bit, &region, &why))
                return Refuse(env.raw_type_code, env.canonical_type_code, head, why);
            name = region.name;
        } else {
            name = br.ReadTV();
            if (name.empty())
                return Refuse(env.raw_type_code, env.canonical_type_code, head,
                              "SCALE name 为空（位位置不符）");
        }
        paper_units = br.ReadBD();
        drawing_units = br.ReadBD();
        is_unit_scale = br.ReadB();
        const std::int64_t expected = IsR2007Plus(source) ? region.start : env.hs;
        if (br.BitPosition() != expected)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "SCALE 数据区停点不闭合（末位未落串区起点/句柄流起点）");
    } catch (const io::BitStreamError& ex) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      std::string("SCALE 数据区解不动（") + ex.what() + "）");
    }

    HandleStreamHead hs_head;
    std::int64_t hs_src_end = env.hs;
    try {
        io::BitReader hb(data);
        hb.SeekBits(env.hs);
        ReadHandleStreamHead(hb, source, head, &hs_head);
        hs_src_end = hb.BitPosition();
    } catch (const io::BitStreamError& ex) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      std::string("SCALE 句柄流解不动（") + ex.what() + "）");
    }

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);
    body.WriteBS(flag);
    if (dst.r2007_plus) {
        body.WriteBD(paper_units);
        body.WriteBD(drawing_units);
        body.WriteB(is_unit_scale);
        const std::int64_t string_start = body.BitPosition();
        WriteScaleCentralTu(body, name);
        WriteScaleStringStreamSize(body, static_cast<std::uint32_t>(body.BitPosition() - string_start));
        body.WriteB(true);
    } else {
        WriteTvCodepage(body, name, false);
        body.WriteBD(paper_units);
        body.WriteBD(drawing_units);
        body.WriteB(is_unit_scale);
    }
    const std::int64_t hs_local = body.BitPosition();
    WriteHandleStreamHead(body, hs_head, head, dst);
    CopyTailPadding(body, data, hs_src_end, env, false);

    NamedObjectFrame out;
    out.status = NamedObjectStatus::kReencoded;
    out.bytes = AssembleFrame(body, hs_local, dst.version);
    out.raw_type_code = env.raw_type_code;
    out.canonical_type_code = env.canonical_type_code;
    out.own_handle = head.own.value;
    return out;
}

}

NamedObjectFrame ReencodeScaleFrame(std::span<const std::uint8_t> data,
                                    const FrameEnvelope& env, DwgVersion source,
                                    const format::TargetShape& dst) {
    ObjectHead head;
    std::string why;
    if (!TryParseObjectHead(data, env.body_bit, source, &head, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "公共头解不动（" + why + "）");
    if (source == dst.version)
        return IdentityFrame(data, env, env.raw_type_code, env.canonical_type_code,
                             head.own.value);
    if (IsR2007Plus(source) || dst.r2007_plus)
        return ReencodeScaleStringRegion(data, env, source, dst, head);

    bool name_empty = false;
    try {
        io::BitReader br(data);
        br.SeekBits(head.body_start_bit);
        (void)br.ReadBS();
        name_empty = br.ReadTV().empty();
        (void)br.ReadBD();
        (void)br.ReadBD();
        (void)br.ReadB();
        if (br.BitPosition() != env.hs)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "数据区停点不闭合（末位未落句柄流起点）");
    } catch (const io::BitStreamError& ex) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      std::string("数据区解不动（") + ex.what() + "）");
    }

    if (name_empty)
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "SCALE name 为空（位位置不符）");

    io::BitReader hb(data);
    hb.SeekBits(env.hs);
    HandleStreamHead hs_head;
    std::int64_t hs_src_end = env.hs;
    try {
        ReadHandleStreamHead(hb, source, head, &hs_head);
        hs_src_end = hb.BitPosition();
    } catch (const io::BitStreamError& ex) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      std::string("句柄流解不动（") + ex.what() + "）");
    }

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);

    body.CopyBitsFrom(data, head.body_start_bit, env.hs - head.body_start_bit);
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

NamedObjectFrame ReencodeMaterialFrame(std::span<const std::uint8_t> data,
                                       const FrameEnvelope& env, DwgVersion source,
                                       const format::TargetShape& dst) {
    ObjectHead head;
    std::string why;
    if (!TryParseObjectHead(data, env.body_bit, source, &head, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "公共头解不动（" + why + "）");
    if (source == dst.version)
        return IdentityFrame(data, env, env.raw_type_code, env.canonical_type_code,
                             head.own.value);

    if (IsR2007Plus(source) || dst.r2007_plus)
        return ReencodeMaterialCrossR2007(data, env, source, dst, head);
    try {
        io::BitReader br(data);
        br.SeekBits(head.body_start_bit);
        (void)br.ReadTV();
        (void)br.ReadTV();
        auto color = [&br] {
            const std::uint8_t flag = br.ReadRC();
            (void)br.ReadBD();
            if (flag == 1) (void)br.ReadBL();
        };
        auto map = [&br] {
            (void)br.ReadBD();
            (void)br.ReadRC();
            (void)br.ReadRC();
            (void)br.ReadRC();
            for (int i = 0; i < 16; ++i) (void)br.ReadBD();
            const std::uint8_t src = br.ReadRC();
            if (src == 1) (void)br.ReadTV();
        };
        color();
        color();
        map();
        color();
        map();
        (void)br.ReadBD();
        map();
        (void)br.ReadBD();
        map();
        map();
        (void)br.ReadBD();
        map();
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
    body.CopyBitsFrom(data, head.body_start_bit, env.hs - head.body_start_bit);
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
