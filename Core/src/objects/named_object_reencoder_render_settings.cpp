#include "named_object_reencoder_internal.hpp"

#include <cstdint>
#include <string>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"

#include "string_region_writer.hpp"
#include "tv_codepage.hpp"

namespace dwg::core::objects {
namespace named_object_detail {

namespace {

constexpr std::int64_t kMaxTextChars = 8192;

struct BitSpan {
    std::int64_t start = 0;
    std::int64_t end = 0;
};

struct SettingsWalk {
    std::vector<BitSpan> text_spans;
    std::vector<std::string> texts;
    std::int64_t scalar_end = 0;
};

bool ReadText(io::BitReader& br, SettingsWalk* w, std::string* why) {
    const std::int64_t start = br.BitPosition();
    std::string s = br.ReadTV();
    if (s.size() > static_cast<std::size_t>(kMaxTextChars)) {
        if (why != nullptr) *why = "渲染设置串超出长度域";
        return false;
    }
    w->texts.push_back(std::move(s));
    w->text_spans.push_back({start, br.BitPosition()});
    return true;
}

bool ReadRapidRtTail(io::BitReader& br) {
    (void)br.ReadBL();
    (void)br.ReadBL();
    (void)br.ReadBL();
    (void)br.ReadBL();
    (void)br.ReadBL();
    (void)br.ReadBL();
    (void)br.ReadBD();
    (void)br.ReadBD();
    (void)br.ReadB();
    return true;
}

bool ReadMentalRayTail(io::BitReader& br, SettingsWalk* w, std::string* why) {
    (void)br.ReadBL();
    (void)br.ReadBL();
    (void)br.ReadBL();
    (void)br.ReadBS();
    (void)br.ReadBD();
    (void)br.ReadBD();
    for (int i = 0; i < 4; ++i) (void)br.ReadBD();
    (void)br.ReadBS();
    (void)br.ReadB();
    (void)br.ReadB();
    (void)br.ReadBL();
    (void)br.ReadBL();
    (void)br.ReadBL();
    (void)br.ReadB();
    (void)br.ReadBL();
    (void)br.ReadB();
    (void)br.ReadBD();
    (void)br.ReadBL();
    (void)br.ReadBL();
    (void)br.ReadBL();
    (void)br.ReadBL();
    (void)br.ReadB();
    (void)br.ReadBL();
    (void)br.ReadB();
    (void)br.ReadB();
    (void)br.ReadB();
    (void)br.ReadBD();
    (void)br.ReadBD();
    (void)br.ReadBD();
    (void)br.ReadBS();
    (void)br.ReadBS();
    (void)br.ReadBD();
    (void)br.ReadBS();
    (void)br.ReadBS();
    (void)br.ReadB();
    if (!ReadText(br, w, why)) return false;
    (void)br.ReadBL();
    (void)br.ReadBS();
    (void)br.ReadBL();
    (void)br.ReadB();
    (void)br.ReadBD();
    return true;
}

bool ReadSettingsWalk(std::span<const std::uint8_t> data, const FrameEnvelope& env,
                      std::int64_t body_start_bit, bool mentalray, SettingsWalk* w,
                      std::string* why) {
    const auto fail = [why](std::string reason) {
        if (why != nullptr) *why = std::move(reason);
        return false;
    };
    try {
        io::BitReader br(data);
        br.SeekBits(body_start_bit);
        const std::int64_t class_version = br.ReadBL();
        (void)class_version;
        if (!ReadText(br, w, why)) return false;
        for (int i = 0; i < 4; ++i) (void)br.ReadB();
        if (!ReadText(br, w, why)) return false;
        if (!ReadText(br, w, why)) return false;
        (void)br.ReadBL();
        if (mentalray) {
            if (!ReadMentalRayTail(br, w, why)) return false;
        } else {
            if (!ReadRapidRtTail(br)) return false;
        }
        w->scalar_end = br.BitPosition();
        if (w->scalar_end != env.hs)
            return fail("数据区停点未落句柄流起点（Δ=" +
                        std::to_string(w->scalar_end - env.hs) + " 位）");
        return true;
    } catch (const io::BitStreamError& ex) {
        return fail(std::string("数据区解不动（") + ex.what() + "）");
    }
}

}

NamedObjectFrame ReencodeRenderSettingsCrossR2007(std::span<const std::uint8_t> data,
                                                  const FrameEnvelope& env, DwgVersion source,
                                                  const format::TargetShape& dst, bool mentalray) {
    ObjectHead head;
    std::string head_why;
    if (!TryParseObjectHead(data, env.body_bit, source, &head, &head_why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "渲染设置公共头解不动（" + head_why + "）");
    const auto refuse = [&](const std::string& reason) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head, reason);
    };
    if (IsR2007Plus(source) || !dst.r2007_plus) return NamedObjectFrame{};

    SettingsWalk w;
    std::string why;
    if (!ReadSettingsWalk(data, env, head.body_start_bit, mentalray, &w, &why)) return refuse(why);
    for (const auto& s : w.texts) {
        if (!TuCentralFits(s)) return refuse("渲染设置串超出 TU 长度域");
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
        return refuse(std::string("句柄流解不动（") + ex.what() + "）");
    }

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);

    std::int64_t pos = head.body_start_bit;
    for (const auto& span : w.text_spans) {
        if (span.start > pos) body.CopyBitsFrom(data, pos, span.start - pos);
        pos = span.end;
    }
    if (w.scalar_end > pos) body.CopyBitsFrom(data, pos, w.scalar_end - pos);

    const StringRegionWrite region = EmitStringRegion(body, w.texts);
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

NamedObjectFrame ReencodeRenderSettingsToR2007(std::span<const std::uint8_t> data,
                                               const FrameEnvelope& env, DwgVersion source,
                                               const format::TargetShape& dst) {
    if (!(IsR2010Plus(source) && dst.version == DwgVersion::kAc1021))
        return NamedObjectFrame{};
    ObjectHead head;
    std::string why;
    if (!TryParseObjectHead(data, env.body_bit, source, &head, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "渲染设置公共头解不动（" + why + "）");
    const std::int64_t crc_bit = (env.frame_end - 2) * 8;
    if (env.hs <= head.body_start_bit || env.hs > crc_bit)
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "渲染设置帧界/句柄流起点不闭合");
    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);
    const std::int64_t hs_local = body.BitPosition() + (env.hs - head.body_start_bit);
    body.CopyBitsFrom(data, head.body_start_bit, crc_bit - head.body_start_bit);
    NamedObjectFrame out;
    out.status = NamedObjectStatus::kReencoded;
    out.bytes = AssembleFrame(body, hs_local, dst.version);
    out.raw_type_code = env.raw_type_code;
    out.canonical_type_code = env.canonical_type_code;
    out.own_handle = head.own.value;
    return out;
}

NamedObjectFrame ReencodeRenderSettingsDowngrade(std::span<const std::uint8_t> data,
                                                  const FrameEnvelope& env, DwgVersion source,
                                                  const format::TargetShape& dst, bool mentalray) {
    if (!(IsR2010Plus(source) && !dst.r2007_plus)) return NamedObjectFrame{};
    ObjectHead head;
    std::string why;
    if (!TryParseObjectHead(data, env.body_bit, source, &head, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "渲染设置公共头解不动（" + why + "）");
    const auto refuse = [&](const std::string& reason) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head, reason);
    };
    StringRegionSpan span;
    if (!TryReadStringRegionSpan(data, env.hs, &span, &why))
        return refuse("渲染设置串区定位失败（" + why + "）");
    if (!span.has_strings) return refuse("渲染设置源帧无集中串区");
    const std::size_t count = mentalray ? 4u : 3u;
    std::vector<std::string> texts;
    std::int64_t tu_end = span.stream_start;
    if (!ReadTuStrings(data, span.stream_start, span.footer_start, count, &texts, &tu_end,
                       &why) ||
        texts.size() != count || tu_end != span.footer_start)
        return refuse("渲染设置串区未恰好解释完（" + why + "）");

    std::int64_t name_pos = 0, environ_pos = 0, mr_pos = 0, scalar_end = 0;
    try {
        io::BitReader br(data);
        br.SeekBits(head.body_start_bit);
        (void)br.ReadBL();
        name_pos = br.BitPosition();
        for (int i = 0; i < 4; ++i) (void)br.ReadB();
        environ_pos = br.BitPosition();
        (void)br.ReadBL();
        if (mentalray) {
            (void)br.ReadBL();
            (void)br.ReadBL();
            (void)br.ReadBL();
            (void)br.ReadBS();
            (void)br.ReadBD();
            (void)br.ReadBD();
            for (int i = 0; i < 4; ++i) (void)br.ReadBD();
            (void)br.ReadBS();
            (void)br.ReadB();
            (void)br.ReadB();
            (void)br.ReadBL();
            (void)br.ReadBL();
            (void)br.ReadBL();
            (void)br.ReadB();
            (void)br.ReadBL();
            (void)br.ReadB();
            (void)br.ReadBD();
            (void)br.ReadBL();
            (void)br.ReadBL();
            (void)br.ReadBL();
            (void)br.ReadBL();
            (void)br.ReadB();
            (void)br.ReadBL();
            (void)br.ReadB();
            (void)br.ReadB();
            (void)br.ReadB();
            (void)br.ReadBD();
            (void)br.ReadBD();
            (void)br.ReadBD();
            (void)br.ReadBS();
            (void)br.ReadBS();
            (void)br.ReadBD();
            (void)br.ReadBS();
            (void)br.ReadBS();
            (void)br.ReadB();
            mr_pos = br.BitPosition();
            (void)br.ReadBL();
            (void)br.ReadBS();
            (void)br.ReadBL();
            (void)br.ReadB();
            (void)br.ReadBD();
        } else {
            (void)br.ReadBL();
            (void)br.ReadBL();
            (void)br.ReadBL();
            (void)br.ReadBL();
            (void)br.ReadBL();
            (void)br.ReadBL();
            (void)br.ReadBD();
            (void)br.ReadBD();
            (void)br.ReadB();
        }
        scalar_end = br.BitPosition();
    } catch (const io::BitStreamError& ex) {
        return refuse(std::string("渲染设置数据区解不动（") + ex.what() + "）");
    }
    if (scalar_end != span.stream_start)
        return refuse("渲染设置标量停点未落串区起点（Δ=" +
                      std::to_string(scalar_end - span.stream_start) + " 位）");

    HandleStreamHead hs_head;
    std::vector<io::HandleReference> rest;
    std::int64_t hs_src_end = env.hs;
    try {
        io::BitReader hb(data);
        hb.SeekBits(env.hs);
        ReadHandleStreamHead(hb, source, head, &hs_head);
        ReadHandleStreamRest(hb, (env.frame_end - 2) * 8, &rest, &hs_src_end);
    } catch (const io::BitStreamError& ex) {
        return refuse(std::string("渲染设置句柄流解不动（") + ex.what() + "）");
    }
    (void)hs_src_end;

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);
    body.CopyBitsFrom(data, head.body_start_bit, name_pos - head.body_start_bit);
    WriteTvCodepage(body, texts[0], !texts[0].empty(), nullptr);
    body.CopyBitsFrom(data, name_pos, environ_pos - name_pos);
    WriteTvCodepage(body, texts[1], !texts[1].empty(), nullptr);
    WriteTvCodepage(body, texts[2], !texts[2].empty(), nullptr);
    const std::int64_t after_desc = mentalray ? mr_pos : scalar_end;
    body.CopyBitsFrom(data, environ_pos, after_desc - environ_pos);
    if (mentalray) {
        WriteTvCodepage(body, texts[3], !texts[3].empty(), nullptr);
        body.CopyBitsFrom(data, mr_pos, scalar_end - mr_pos);
    }
    const std::int64_t hs_local = body.BitPosition();
    WriteHandleStreamHead(body, hs_head, head, dst);
    for (const auto& ref : rest) body.WriteHandleRef(ref.code, ref.value);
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
