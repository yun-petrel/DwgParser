#include "named_object_reencoder_internal.hpp"

#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/object_frame.hpp"

#include "edit_ops_strings.hpp"
#include "string_region_writer.hpp"

namespace dwg::core::objects {
namespace named_object_detail {

namespace {

constexpr std::int32_t kMaxTsReactors = 8;
constexpr std::int32_t kMaxTsOverrides = 8;
constexpr std::int32_t kMaxTsBorders = 6;
constexpr std::int32_t kMaxTsPoolStrings = 64;
constexpr double kMaxTsMargin = 1e6;

struct RichCmc {
    std::int32_t index = 0;
    std::uint32_t rgb = 0;
    std::uint8_t flag = 0;
};

struct RichCell {
    bool has_body = false;
    double text_height = 0.0;
    std::int32_t alignment = 0;
    std::int32_t vdt = 0;
    std::int32_t vut = 0;
    double margin_vert = 0.0;
    double margin_horiz = 0.0;
    RichCmc bg;
    RichCmc content;
    std::int32_t num_borders = 0;
    std::int32_t lw[kMaxTsBorders] = {};
    bool vis[kMaxTsBorders] = {};
    RichCmc col[kMaxTsBorders];
};

struct RichStyle {
    std::string name;
    std::int32_t flags = 0;
    double horiz = 0.0;
    double vert = 0.0;
    RichCell base;
    RichCell rows[3];
    bool row_ok[3] = {false, false, false};
    int bodies = 0;
    std::vector<int> ovr_bl3;
    std::vector<int> ovr_borders;
    std::uint64_t tsty[3] = {0, 0, 0};
    std::int64_t hs_end = 0;
};

bool ReadRichCmc(io::BitReader& br, RichCmc* out, std::string* why) {
    try {
        const CmcSlot slot = ReadCmcSlot(br, false);
        out->index = slot.index;
        out->rgb = slot.rgb;
        out->flag = slot.flag;
        return true;
    } catch (const io::BitStreamError& ex) {
        *why = std::string("富形 CMC 解不动（") + ex.what() + "）";
        return false;
    }
}

bool ReadRichCell(io::BitReader& br, RichCell* c, std::string* why) {
    (void)br.ReadBL();
    const std::int32_t data_flags = br.ReadBS();
    if (data_flags < 0) {
        *why = "富形 cellstyle data_flags 负值";
        return false;
    }
    if (data_flags == 0) return true;
    c->has_body = true;
    (void)br.ReadBL();
    (void)br.ReadBL();
    if (!ReadRichCmc(br, &c->bg, why)) return false;
    (void)br.ReadBL();
    (void)br.ReadBL();
    (void)br.ReadBL();
    c->vdt = br.ReadBL();
    c->vut = br.ReadBL();
    if (c->vdt < 0 || c->vdt > 1024 || c->vut < 0 || c->vut > 200) {
        *why = "富形 cf 值域越界（vdt=" + std::to_string(c->vdt) + "/vut=" +
               std::to_string(c->vut) + "）";
        return false;
    }

    (void)br.ReadBD();
    (void)br.ReadBD();
    c->alignment = br.ReadBL();
    if (!ReadRichCmc(br, &c->content, why)) return false;
    c->text_height = br.ReadBD();
    if (!std::isfinite(c->text_height) || c->text_height < 0.0 ||
        c->text_height > kMaxTsMargin) {
        *why = "富形 text_height 非法";
        return false;
    }
    const std::int32_t margin_ovr = br.ReadBS();
    if (margin_ovr < 0) {
        *why = "富形 margin_override_flags 负值";
        return false;
    }
    double m0 = 0.0;
    double m1 = 0.0;
    if (margin_ovr != 0) {
        m0 = br.ReadBD();
        m1 = br.ReadBD();
        if (!std::isfinite(m0) || !std::isfinite(m1) || std::abs(m0) > kMaxTsMargin ||
            std::abs(m1) > kMaxTsMargin) {
            *why = "富形边距非法";
            return false;
        }
        c->margin_vert = m0;
        c->margin_horiz = m1;
        for (int i = 0; i < 4; ++i) (void)br.ReadBD();
    }
    c->num_borders = br.ReadBL();
    if (c->num_borders < 0 || c->num_borders > kMaxTsBorders) {
        *why = "富形 num_borders 越界=" + std::to_string(c->num_borders);
        return false;
    }
    for (std::int32_t k = 0; k < c->num_borders; ++k) {
        const std::int32_t mask = br.ReadBL();
        if (mask < 0) {
            *why = "富形 border mask 负值";
            return false;
        }
        if (mask == 0) continue;
        (void)br.ReadBL();
        c->vis[k] = br.ReadBL() != 0;
        if (!ReadRichCmc(br, &c->col[k], why)) return false;
        c->lw[k] = br.ReadBL();
        (void)br.ReadBL();
        (void)br.ReadBD();
    }
    return true;
}

bool ReadAllPool(std::span<const std::uint8_t> data, std::int64_t start, std::int64_t end,
                 std::vector<std::string>* out, std::string* why) {
    try {
        io::BitReader sr(data);
        sr.SeekBits(start);
        sr.SetStringMode(io::StringMode::kTu);
        std::vector<std::string> pool;
        while (sr.BitPosition() < end) {
            if (static_cast<std::int32_t>(pool.size()) >= kMaxTsPoolStrings) {
                *why = "集中串枚数越界";
                return false;
            }
            pool.push_back(sr.ReadTV());
        }
        if (sr.BitPosition() != end) {
            *why = "集中串区未按 TU 恰好解释完";
            return false;
        }
        *out = std::move(pool);
        return true;
    } catch (const io::BitStreamError& ex) {
        *why = std::string("集中串区解不动（") + ex.what() + "）";
        return false;
    }
}

bool ReadRichStyle(std::span<const std::uint8_t> data, const FrameEnvelope& env,
                   DwgVersion source, const ObjectHead& head, RichStyle* v, std::string* why) {
    std::int64_t scalar_end = 0;
    int num_ovr = 0;
    RichCell ovr_cells[kMaxTsOverrides];
    int ovr_bl3[kMaxTsOverrides] = {};
    try {
        io::BitReader br(data);
        br.SeekBits(head.body_start_bit);
        const std::uint8_t hdr_rc = br.ReadRC();
        if (hdr_rc != 0) {
            *why = "富形表头 RC≠0";
            return false;
        }
        v->flags = br.ReadBL();
        if (v->flags < 0 || v->flags > 1024) {
            *why = "富形表头 flags 越界";
            return false;
        }
        if (br.ReadBL() != 101) {
            *why = "富形表头第三枚 BL≠101";
            return false;
        }
        if (!ReadRichCell(br, &v->base, why)) return false;
        if (v->base.has_body) ++v->bodies;

        v->horiz = v->base.margin_horiz;
        v->vert = v->base.margin_vert;
        (void)br.ReadBL();
        (void)br.ReadBL();
        num_ovr = br.ReadBL();
        if (num_ovr < 0 || num_ovr > kMaxTsOverrides) {
            *why = "富形 numoverrides 越界=" + std::to_string(num_ovr);
            return false;
        }
        for (int i = 0; i < num_ovr; ++i) {
            const std::int32_t bl3 = br.ReadBL();
            if (bl3 < 0 || bl3 > 8) {
                *why = "富形 override bl3 越界";
                return false;
            }
            RichCell cell;
            if (!ReadRichCell(br, &cell, why)) return false;
            if (cell.has_body) ++v->bodies;
            (void)br.ReadBL();
            (void)br.ReadBL();
            ovr_cells[i] = cell;
            ovr_bl3[i] = bl3;
            v->ovr_bl3.push_back(bl3);
            v->ovr_borders.push_back(cell.num_borders);
        }
        scalar_end = br.BitPosition();
    } catch (const io::BitStreamError& ex) {
        *why = std::string("富形数据区解不动（") + ex.what() + "）";
        return false;
    }
    (void)source;

    StringRegionSpan span;
    std::string span_why;
    if (!TryReadStringRegionSpan(data, env.hs, &span, &span_why)) {
        *why = "集中串区定位失败（" + span_why + "）";
        return false;
    }
    if (!span.has_strings) {
        *why = "R2010+ TABLESTYLE 无串页脚（has_strings=0）";
        return false;
    }
    if (scalar_end != span.stream_start) {
        *why = "富形标量停点未恰落串区起点（Δ=" +
               std::to_string(scalar_end - span.stream_start) + " 位）";
        return false;
    }
    std::vector<std::string> pool;
    if (!ReadAllPool(data, span.stream_start, span.footer_start, &pool, &span_why)) {
        *why = span_why;
        return false;
    }
    if (pool.empty() || pool[0].empty() || pool[0].size() > 255) {
        *why = "富形样式名缺失或超 255";
        return false;
    }
    const std::size_t need = 1 + 2 * static_cast<std::size_t>(v->bodies);
    if (pool.size() < need) {
        *why = "集中串枚数不足（实测 " + std::to_string(pool.size()) + " / 名义 " +
               std::to_string(need) + "）";
        return false;
    }
    v->name = pool[0];

    for (int i = 0; i < num_ovr; ++i) {
        const int slot = (ovr_bl3[i] == 3) ? 0 : (ovr_bl3[i] == 1) ? 1 : (ovr_bl3[i] == 2) ? 2 : -1;
        if (slot < 0 || v->row_ok[slot]) continue;
        v->rows[slot] = ovr_cells[i];
        v->row_ok[slot] = true;
    }

    try {
        io::BitReader hb(data);
        hb.SeekBits(env.hs);
        HandleStreamHead hs_head;
        if (!ReadHandleStreamHead(hb, source, head, &hs_head)) {
            *why = "富形句柄流公共段解不动";
            return false;
        }
        const std::int64_t frame_end_bits = static_cast<std::int64_t>(env.frame_end - 2) * 8;
        auto read_ref = [&](io::HandleReference* out) {
            if (hb.BitPosition() + 8 > frame_end_bits) return false;
            *out = hb.ReadHandle();
            return true;
        };
        io::HandleReference ref;
        if (!read_ref(&ref)) {
            *why = "富形句柄流 hardown 越界";
            return false;
        }
        std::uint64_t base_tsty = 0;
        if (!read_ref(&ref) || ref.code != 5) {
            *why = "富形句柄流 base tsty 码≠5";
            return false;
        }
        base_tsty = ref.value;
        for (std::int32_t b = 0; b < v->base.num_borders; ++b)
            if (!read_ref(&ref)) {
                *why = "富形句柄流 base 边框引用越界";
                return false;
            }
        std::vector<std::pair<int, std::uint64_t>> ovr_tsty;
        for (std::size_t i = 0; i < v->ovr_bl3.size(); ++i) {
            if (!read_ref(&ref) || ref.code != 5) {
                *why = "富形句柄流覆盖 tsty 码≠5";
                return false;
            }
            ovr_tsty.emplace_back(v->ovr_bl3[i], ref.value);
            for (int b = 0; b < v->ovr_borders[i]; ++b)
                if (!read_ref(&ref)) {
                    *why = "富形句柄流覆盖边框引用越界";
                    return false;
                }
        }
        const auto tsty_for = [&](int bl3) {
            for (const auto& [b3, t] : ovr_tsty)
                if (b3 == bl3) return t;
            return base_tsty;
        };
        v->tsty[0] = tsty_for(3);
        v->tsty[1] = tsty_for(1);
        v->tsty[2] = tsty_for(2);
        v->hs_end = hb.BitPosition();
        return true;
    } catch (const io::BitStreamError& ex) {
        *why = std::string("富形句柄流解不动（") + ex.what() + "）";
        return false;
    }
}

void WriteCmcTriple(io::BitWriter& body, const RichCmc& c) {
    body.WriteBS(static_cast<std::int16_t>(c.index));
    body.WriteBL(c.rgb);
    body.WriteRC(c.flag);
}

bool WriteThinRow(io::BitWriter& body, const RichCell* row, bool with_r07a, std::string* why) {
    const RichCell empty;
    const RichCell* r = row != nullptr ? row : &empty;
    if (!std::isfinite(r->text_height) || std::abs(r->text_height) > kMaxTsMargin) {
        *why = "行文字高非法";
        return false;
    }
    if (r->alignment < -32768 || r->alignment > 32767 || r->vdt < 0 || r->vut < 0) {
        *why = "行字段超出目标位宽";
        return false;
    }
    body.WriteBD(r->text_height);
    body.WriteBS(static_cast<std::int16_t>(r->alignment));
    WriteCmcTriple(body, r->content);
    WriteCmcTriple(body, r->bg);
    body.WriteB(false);
    for (int k = 0; k < kMaxTsBorders; ++k) {
        if (r->lw[k] < -32768 || r->lw[k] > 32767) {
            *why = "边框线宽超出 BS 位宽";
            return false;
        }
        body.WriteBS(static_cast<std::int16_t>(r->lw[k]));
        body.WriteB(r->vis[k]);
        WriteCmcTriple(body, r->col[k]);
    }
    if (with_r07a) {
        body.WriteBL(static_cast<std::uint32_t>(r->vdt));
        body.WriteBL(static_cast<std::uint32_t>(r->vut));
    }
    return true;
}

}

NamedObjectFrame ReencodeTableStyleDowngrade(std::span<const std::uint8_t> data,
                                             const FrameEnvelope& env, DwgVersion source,
                                             const format::TargetShape& dst,
                                             const ObjectHead& head) {
    const auto refuse = [&](const std::string& reason) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head, reason);
    };
    const bool dst_r2007 = dst.r2007_plus;

    RichStyle v;
    std::string why;
    if (!ReadRichStyle(data, env, source, head, &v, &why)) return refuse(why);

    if (dst_r2007) {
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
        if (!ReadHandleStreamHead(hb, source, head, &hs_head))
            return refuse("句柄流公共段解不动");

        hs_src_end = v.hs_end;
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

    if (!dst_r2007) {
        try {
            body.WriteTV(v.name, false);
        } catch (const std::length_error&) {
            return refuse("name 超出 TV 码页域");
        }
    }
    body.WriteBS(0);
    body.WriteBS(static_cast<std::int16_t>(v.flags));
    body.WriteBD(v.horiz);
    body.WriteBD(v.vert);
    body.WriteB(false);
    body.WriteB(false);
    for (int r = 0; r < 3; ++r) {
        if (!WriteThinRow(body, v.row_ok[r] ? &v.rows[r] : nullptr, dst_r2007, &why))
            return refuse(why);
    }

    if (dst_r2007) {
        const StringRegionWrite region = EmitStringRegion(body, {v.name, "", "", ""});
        if (region.hs_local < 0) return refuse("串区重发不可表达（位长越界）");
        WriteHandleStreamHead(body, hs_head, head, dst);
        body.WriteHandleRef(5, v.tsty[1]);
        body.WriteHandleRef(5, v.tsty[2]);
        body.WriteHandleRef(5, v.tsty[0]);
        CopyTailPadding(body, data, hs_src_end, env, false);
        std::string check_why;
        std::vector<std::uint8_t> bytes =
            AssembleFrameChecked(body, region, dst.version, &check_why);
        if (bytes.empty()) return refuse("装壳自证失败（" + check_why + "）");
        out.status = NamedObjectStatus::kReencoded;
        out.bytes = std::move(bytes);
        return out;
    }

    const std::int64_t hs_local = body.BitPosition();
    WriteHandleStreamHead(body, hs_head, head, dst);
    body.WriteHandleRef(5, v.tsty[1]);
    body.WriteHandleRef(5, v.tsty[2]);
    body.WriteHandleRef(5, v.tsty[0]);
    CopyTailPadding(body, data, hs_src_end, env, false);

    out.status = NamedObjectStatus::kReencoded;
    out.bytes = AssembleFrame(body, hs_local, dst.version);
    return out;
}

}
}
