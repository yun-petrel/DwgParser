#include "named_object_reencoder_internal.hpp"

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"

#include "string_region_writer.hpp"

namespace dwg::core::objects {
namespace named_object_detail {
namespace {

constexpr double kMaxBdReasonable = 1e12;

struct TsCmc {
    std::int32_t index = 0;
    std::uint32_t rgb = 0;
    std::uint8_t flag = 0;
};

struct TsRow {
    double text_height = 0.0;
    std::int32_t alignment = 0;
    TsCmc text_color;
    TsCmc fill_color;
    bool has_bg = false;
    std::int32_t border_lw[6] = {};
    bool border_vis[6] = {};
    TsCmc border_col[6];
    std::int32_t data_type = 512;
    std::int32_t unit_type = 0;
};

struct TsValues {
    std::string name;
    std::int32_t flow = 0;
    std::int32_t flags = 0;
    double horiz = 0.0;
    double vert = 0.0;
    bool title_sup = false;
    bool header_sup = false;
    TsRow rows[3];
};

bool ReadCmcInto(io::BitReader& br, TsCmc* out, std::string* why) {
    try {
        const CmcSlot slot = ReadCmcSlot(br, false);
        if (slot.has_name_strings) {
            *why = "TABLESTYLE CMC 带色名/色簿串（跨档串形转换另票）";
            return false;
        }
        out->index = slot.index;
        out->rgb = slot.rgb;
        out->flag = slot.flag;
        return true;
    } catch (const io::BitStreamError& ex) {
        *why = std::string("CMC 解不动（") + ex.what() + "）";
        return false;
    }
}

bool ReadRows(io::BitReader& br, bool with_r07a, TsRow* rows, std::string* why) {
    try {
        for (int r = 0; r < 3; ++r) {
            TsRow& row = rows[r];
            row.text_height = br.ReadBD();
            if (!std::isfinite(row.text_height) || std::abs(row.text_height) > kMaxBdReasonable) {
                *why = "行文字高非法";
                return false;
            }
            row.alignment = br.ReadBS();
            if (!ReadCmcInto(br, &row.text_color, why)) return false;
            if (!ReadCmcInto(br, &row.fill_color, why)) return false;
            row.has_bg = br.ReadB();
            for (int k = 0; k < 6; ++k) {
                row.border_lw[k] = br.ReadBS();
                row.border_vis[k] = br.ReadB();
                if (!ReadCmcInto(br, &row.border_col[k], why)) return false;
            }
            if (with_r07a) {
                row.data_type = br.ReadBL();
                row.unit_type = br.ReadBL();
            }
        }
        return true;
    } catch (const io::BitStreamError& ex) {
        *why = std::string("行区解不动（") + ex.what() + "）";
        return false;
    }
}

bool ReadPreR2007(std::span<const std::uint8_t> data, const FrameEnvelope& env, DwgVersion source,
                  const ObjectHead& head, TsValues* v, std::string* why) {
    try {
        io::BitReader br(data);
        br.SeekBits(head.body_start_bit);
        br.SetStringMode(io::StringMode::kTv);
        v->name = br.ReadTV();
        if (v->name.empty() || v->name.size() > 255) {
            *why = "name 长度非法=" + std::to_string(v->name.size());
            return false;
        }
        v->flow = br.ReadBS();
        v->flags = br.ReadBS();
        v->horiz = br.ReadBD();
        v->vert = br.ReadBD();
        if (!std::isfinite(v->horiz) || std::abs(v->horiz) > kMaxBdReasonable ||
            !std::isfinite(v->vert) || std::abs(v->vert) > kMaxBdReasonable) {
            *why = "cell margin 非法";
            return false;
        }
        v->title_sup = br.ReadB();
        v->header_sup = br.ReadB();
        if (!ReadRows(br, false, v->rows, why)) return false;
        if (br.BitPosition() != env.hs) {
            *why = "数据区停点不闭合（末位未落句柄流起点）";
            return false;
        }
        (void)source;
        return true;
    } catch (const io::BitStreamError& ex) {
        *why = std::string("旧形数据区解不动（") + ex.what() + "）";
        return false;
    }
}

bool ReadAc1021(std::span<const std::uint8_t> data, const FrameEnvelope& env,
                const ObjectHead& head, TsValues* v, std::string* why) {
    StringRegionSpan span;
    if (!TryReadStringRegionSpan(data, env.hs, &span, why)) {
        *why = "集中串区定位失败（" + *why + "）";
        return false;
    }
    if (!span.has_strings) {
        *why = "R2007+ TABLESTYLE 无串页脚（has_strings=0）";
        return false;
    }
    std::vector<std::string> strings;
    std::int64_t end = 0;
    if (!ReadTuStrings(data, span.stream_start, span.footer_start, 4, &strings, &end, why)) {
        *why = "串区 4 枚 TU 解不动（" + *why + "）";
        return false;
    }
    if (end != span.footer_start) {
        *why = "串区未被 4 枚 TU 恰好解释完（形制不符）";
        return false;
    }
    v->name = strings[0];
    if (v->name.empty() || v->name.size() > 255) {
        *why = "name 长度非法=" + std::to_string(v->name.size());
        return false;
    }
    try {
        io::BitReader br(data);
        br.SeekBits(head.body_start_bit);
        v->flow = br.ReadBS();
        v->flags = br.ReadBS();
        v->horiz = br.ReadBD();
        v->vert = br.ReadBD();
        if (!std::isfinite(v->horiz) || std::abs(v->horiz) > kMaxBdReasonable ||
            !std::isfinite(v->vert) || std::abs(v->vert) > kMaxBdReasonable) {
            *why = "cell margin 非法";
            return false;
        }
        v->title_sup = br.ReadB();
        v->header_sup = br.ReadB();
        if (!ReadRows(br, true, v->rows, why)) return false;
        if (br.BitPosition() != span.stream_start) {
            *why = "数据区停点未恰落串区起点";
            return false;
        }
        return true;
    } catch (const io::BitStreamError& ex) {
        *why = std::string("AC1021 数据区解不动（") + ex.what() + "）";
        return false;
    }
}

void WriteCmcTriple(io::BitWriter& body, const TsCmc& c) {
    body.WriteBS(static_cast<std::int16_t>(c.index));
    body.WriteBL(c.rgb);
    body.WriteRC(c.flag);
}

bool WriteRows(io::BitWriter& body, const TsValues& v, bool with_r07a, std::string* why) {
    for (int r = 0; r < 3; ++r) {
        const TsRow& row = v.rows[r];
        if (!std::isfinite(row.text_height) || std::abs(row.text_height) > kMaxBdReasonable) {
            *why = "行文字高非法";
            return false;
        }
        if (row.alignment < -32768 || row.alignment > 32767 ||
            row.data_type < 0 || row.unit_type < 0) {
            *why = "行字段超出目标位宽";
            return false;
        }
        body.WriteBD(row.text_height);
        body.WriteBS(static_cast<std::int16_t>(row.alignment));
        WriteCmcTriple(body, row.text_color);
        WriteCmcTriple(body, row.fill_color);
        body.WriteB(row.has_bg);
        for (int k = 0; k < 6; ++k) {
            if (row.border_lw[k] < -32768 || row.border_lw[k] > 32767) {
                *why = "边框线宽超出 BS 位宽";
                return false;
            }
            body.WriteBS(static_cast<std::int16_t>(row.border_lw[k]));
            body.WriteB(row.border_vis[k]);
            WriteCmcTriple(body, row.border_col[k]);
        }
        if (with_r07a) {
            body.WriteBL(static_cast<std::uint32_t>(row.data_type));
            body.WriteBL(static_cast<std::uint32_t>(row.unit_type));
        }
    }
    return true;
}

bool WriteR2010CellStyle(io::BitWriter& body, const TsRow& row, double th, std::int32_t align,
                         std::int32_t vdt, std::int32_t vut, std::int32_t merge, double m0,
                         double m1, bool margins, std::string* why) {
    if (!std::isfinite(th) || std::abs(th) > kMaxBdReasonable || vdt < 0 || vut < 0 ||
        merge < 0 || (margins && (!std::isfinite(m0) || !std::isfinite(m1)))) {
        *why = "R2010 cellstyle 字段非法";
        return false;
    }
    body.WriteBL(5);
    body.WriteBS(1);
    body.WriteBL(0);
    body.WriteBL(static_cast<std::uint32_t>(merge));
    WriteCmcTriple(body, row.fill_color);
    body.WriteBL(1);
    body.WriteBL(0);
    body.WriteBL(0);
    body.WriteBL(static_cast<std::uint32_t>(vdt));
    body.WriteBL(static_cast<std::uint32_t>(vut));
    body.WriteBD(0.0);
    body.WriteBD(1.0);
    body.WriteBL(static_cast<std::uint32_t>(align));
    WriteCmcTriple(body, row.text_color);
    body.WriteBD(th);
    body.WriteBS(margins ? static_cast<std::int16_t>(1) : static_cast<std::int16_t>(0));
    if (margins) {
        body.WriteBD(m0);
        body.WriteBD(m1);
        body.WriteBD(0.06);
        body.WriteBD(0.06);
        body.WriteBD(0.18);
        body.WriteBD(0.18);
    }
    body.WriteBL(6);
    for (int i = 0; i < 6; ++i) {
        body.WriteBL(static_cast<std::uint32_t>(1 << i));
        body.WriteBL(0);
        body.WriteBL(1);
        WriteCmcTriple(body, row.border_col[i]);
        body.WriteBL(static_cast<std::uint32_t>(row.border_lw[i]));
        body.WriteBL(0);
        body.WriteBD(0.045);
    }
    return true;
}

bool WriteR2010Style(io::BitWriter& body, const TsValues& v, std::string* why) {
    body.WriteRC(0);
    body.WriteBL(static_cast<std::uint32_t>(v.flags));
    body.WriteBL(101);
    const bool margins = v.horiz != 0.0 || v.vert != 0.0;

    if (!WriteR2010CellStyle(body, v.rows[0], 0.18, 1, 4, 0, 0, 0.06, 0.06, margins, why))
        return false;
    body.WriteBL(4);
    body.WriteBL(2);
    body.WriteBL(3);
    body.WriteBL(1);
    if (!WriteR2010CellStyle(body, v.rows[1], v.rows[1].text_height, v.rows[1].alignment,
                             v.rows[1].data_type, v.rows[1].unit_type, 0x8000, v.vert, v.horiz,
                             margins, why))
        return false;
    body.WriteBL(1);
    body.WriteBL(1);
    body.WriteBL(2);
    if (!WriteR2010CellStyle(body, v.rows[2], v.rows[2].text_height, v.rows[2].alignment,
                             v.rows[2].data_type, v.rows[2].unit_type, 0, v.vert, v.horiz,
                             margins, why))
        return false;
    body.WriteBL(2);
    body.WriteBL(1);
    body.WriteBL(3);
    if (!WriteR2010CellStyle(body, v.rows[0], v.rows[0].text_height, v.rows[0].alignment,
                             v.rows[0].data_type, v.rows[0].unit_type, 0, v.vert, v.horiz,
                             margins, why))
        return false;
    body.WriteBL(3);
    body.WriteBL(2);
    return true;
}

}

NamedObjectFrame ReencodeTableStyleCrossR2007(std::span<const std::uint8_t> data,
                                              const FrameEnvelope& env, DwgVersion source,
                                              const format::TargetShape& dst,
                                              const ObjectHead& head) {
    const auto refuse = [&](const std::string& reason) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head, reason);
    };

    if (IsR2010Plus(source) && !dst.r2010_plus)
        return ReencodeTableStyleDowngrade(data, env, source, dst, head);
    if (IsR2010Plus(source)) return refuse("TABLESTYLE R2010+ 源同档对由整段搬运旁路负责");

    TsValues v;
    std::string why;
    const bool src_r2007 = IsR2007Plus(source);
    if (src_r2007) {
        if (!ReadAc1021(data, env, head, &v, &why)) return refuse(why);
    } else {
        if (!ReadPreR2007(data, env, source, head, &v, &why)) return refuse(why);
    }

    if (dst.r2007_plus) {
        if (!TuCentralFits(v.name)) return refuse("name 超出 TU 长度域");
    } else if (!TvInlineFits(v.name)) {
        return refuse("name 超出 TV 长度域");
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

    NamedObjectFrame out;
    out.raw_type_code = env.raw_type_code;
    out.canonical_type_code = env.canonical_type_code;
    out.own_handle = head.own.value;

    if (!dst.r2007_plus) {

        try {
            body.WriteTV(v.name, false);
        } catch (const std::length_error&) {
            return refuse("name 超出 TV 码页域");
        }
        body.WriteBS(static_cast<std::int16_t>(v.flow));
        body.WriteBS(static_cast<std::int16_t>(v.flags));
        body.WriteBD(v.horiz);
        body.WriteBD(v.vert);
        body.WriteB(v.title_sup);
        body.WriteB(v.header_sup);
        if (!WriteRows(body, v, false, &why)) return refuse(why);
        const std::int64_t hs_local = body.BitPosition();
        WriteHandleStreamHead(body, hs_head, head, dst);
        for (const auto& r : rest) body.WriteHandleRef(r.code, r.value);
        CopyTailPadding(body, data, hs_src_end, env, source == dst.version);
        out.status = NamedObjectStatus::kReencoded;
        out.bytes = AssembleFrame(body, hs_local, dst.version);
        return out;
    }

    if (dst.version == DwgVersion::kAc1021) {

        body.WriteBS(static_cast<std::int16_t>(v.flow));
        body.WriteBS(static_cast<std::int16_t>(v.flags));
        body.WriteBD(v.horiz);
        body.WriteBD(v.vert);
        body.WriteB(v.title_sup);
        body.WriteB(v.header_sup);
        if (!WriteRows(body, v, true, &why)) return refuse(why);
        const StringRegionWrite region = EmitStringRegion(body, {v.name, "", "", ""});
        if (region.hs_local < 0) return refuse("串区重发不可表达（位长越界）");
        WriteHandleStreamHead(body, hs_head, head, dst);
        for (const auto& r : rest) body.WriteHandleRef(r.code, r.value);
        CopyTailPadding(body, data, hs_src_end, env, source == dst.version);
        std::string check_why;
        std::vector<std::uint8_t> bytes =
            AssembleFrameChecked(body, region, dst.version, &check_why);
        if (bytes.empty()) return refuse("装壳自证失败（" + check_why + "）");
        out.status = NamedObjectStatus::kReencoded;
        out.bytes = std::move(bytes);
        return out;
    }

    if (!WriteR2010Style(body, v, &why)) return refuse(why);
    const StringRegionWrite region =
        EmitStringRegion(body, {v.name, "", "Table", "", "_TITLE", "", "_HEADER", "", "_DATA"});
    if (region.hs_local < 0) return refuse("串区重发不可表达（位长越界）");
    WriteHandleStreamHead(body, hs_head, head, dst);

    std::vector<io::HandleReference> tsty;
    std::int64_t hs_after_tsty = env.hs;
    try {
        io::BitReader hb(data);
        hb.SeekBits(env.hs);
        HandleStreamHead hs_verify;
        if (!ReadHandleStreamHead(hb, source, head, &hs_verify))
            return refuse("R2010+ 目标：源句柄流公共段解不动");
        for (int i = 0; i < 3; ++i) {
            const io::HandleReference r = hb.ReadHandle();
            if (r.code != 5) return refuse("R2010+ 目标行样式 tsty 码≠5");
            tsty.push_back(r);
        }
        hs_after_tsty = hb.BitPosition();
    } catch (const io::BitStreamError& ex) {
        return refuse(std::string("R2010+ 目标：源句柄流三枚 tsty 解不动（") + ex.what() + "）");
    }
    body.WriteHandleRef(3, 0);
    body.WriteHandleRef(5, 0);
    for (int k = 0; k < 6; ++k) body.WriteHandleRef(5, 0);
    for (const auto& r : tsty) {
        body.WriteHandleRef(r.code, r.value);
        for (int k = 0; k < 6; ++k) body.WriteHandleRef(5, 0);
    }
    CopyTailPadding(body, data, hs_after_tsty, env, source == dst.version);
    std::string check_why;
    std::vector<std::uint8_t> bytes = AssembleFrameChecked(body, region, dst.version, &check_why);
    if (bytes.empty()) return refuse("装壳自证失败（" + check_why + "）");
    out.status = NamedObjectStatus::kReencoded;
    out.bytes = std::move(bytes);
    return out;
}

}
}
