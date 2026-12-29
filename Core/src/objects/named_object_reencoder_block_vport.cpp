#include "named_object_reencoder_internal.hpp"

#include <algorithm>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/edit_ops.hpp"
#include "dwg/core/objects/object_frame.hpp"
#include "dwg/core/objects/object_walker.hpp"

#include "edit_ops_strings.hpp"
#include "string_region_writer.hpp"

namespace dwg::core::objects {
namespace named_object_detail {

namespace {
constexpr std::int64_t kBsStringMax = 32767;
}

bool TvInlineFits(const std::string& s) {
    return static_cast<std::int64_t>(EncodeCodepage(s).size()) <= kBsStringMax;
}
bool TuCentralFits(const std::string& s) {
    return static_cast<std::int64_t>(ToUtf16(s).size()) <= kBsStringMax;
}

namespace {

constexpr std::int64_t kMaxBlockOwned = 4096;
constexpr std::int64_t kMaxPreviewBytes = 0xA00000;
constexpr std::int64_t kMaxInserts = 0xF000;

void DedupeOwnedHandles(std::vector<std::uint64_t>* owned) {
    if (owned == nullptr || owned->empty()) return;
    std::set<std::uint64_t> seen;
    std::vector<std::uint64_t> unique;
    unique.reserve(owned->size());
    for (const auto h : *owned)
        if (seen.insert(h).second) unique.push_back(h);
    if (unique.size() != owned->size()) *owned = std::move(unique);
}

std::string Hex64(std::uint64_t v) {
    if (v == 0) return "0";
    std::string s;
    for (; v != 0; v >>= 4) s.push_back("0123456789ABCDEF"[v & 0xF]);
    return std::string(s.rbegin(), s.rend());
}

struct BlockBodyWalk {
    std::int64_t flags_end = 0;
    std::int64_t num_owned_start = 0;
    std::int64_t num_owned_end = 0;
    std::int64_t num_owned = -1;
};

}

namespace {

struct BlockCrossValues {
    std::string name;
    std::string xref_pname;
    std::string description;
    bool xref_ref = true;
    std::int16_t xref_resolved = 0;
    bool xref_dep = false;
    bool anonymous = false;
    bool has_attrs = false;
    bool blk_is_xref = false;
    bool xref_overlaid = false;
    bool xref_loaded = false;
    std::int64_t num_owned = -1;
    double base_x = 0.0;
    double base_y = 0.0;
    double base_z = 0.0;
    std::vector<std::uint8_t> insert_marks;
    std::int64_t preview_size = 0;
    std::int64_t preview_start_bit = -1;
    std::int64_t preview_end_bit = -1;
    std::int16_t insert_units = 0;
    bool explodable = true;
    std::uint8_t block_scaling = 0;
};

bool ReadBlockCrossValues(std::span<const std::uint8_t> data, const FrameEnvelope& env,
                          DwgVersion source, bool r2007_source, std::int64_t body_start_bit,
                          BlockCrossValues* v, std::string* why) {
    const auto fail = [why](std::string reason) {
        if (why != nullptr) *why = std::move(reason);
        return false;
    };
    try {
        io::BitReader br(data);
        br.SeekBits(body_start_bit);
        std::int64_t scalar_end = -1;
        if (!r2007_source) {
            v->name = br.ReadTV();
            if (v->name.empty()) return fail("BLOCK_HEADER 名字为空（位位置不符）");
            v->xref_ref = br.ReadB();
            v->xref_resolved = br.ReadBS();
            v->xref_dep = br.ReadB();
        } else {
            v->xref_resolved = br.ReadBS();
        }
        v->anonymous = br.ReadB();
        v->has_attrs = br.ReadB();
        v->blk_is_xref = br.ReadB();
        v->xref_overlaid = br.ReadB();
        v->xref_loaded = br.ReadB();
        if (IsR2004Plus(source)) {
            v->num_owned = br.ReadBL();
            if (v->num_owned < 0 || v->num_owned > kMaxBlockOwned)
                return fail("num_owned 越界=" + std::to_string(v->num_owned));
        }
        v->base_x = br.ReadBD();
        v->base_y = br.ReadBD();
        v->base_z = br.ReadBD();
        if (!r2007_source) {
            v->xref_pname = br.ReadTV();
        }
        std::int64_t inserts = 0;
        while (true) {
            const std::uint8_t rc = static_cast<std::uint8_t>(br.ReadRC());
            if (rc == 0) break;
            v->insert_marks.push_back(rc);
            if (++inserts > kMaxInserts)
                return fail("num_inserts 越界（RC 循环未终止）");
        }
        if (!r2007_source) {
            v->description = br.ReadTV();
        }
        v->preview_size = br.ReadBL();
        if (v->preview_size < 0 || v->preview_size > kMaxPreviewBytes)
            return fail("preview_size 越界=" + std::to_string(v->preview_size));
        v->preview_start_bit = br.BitPosition();
        if (v->preview_start_bit + v->preview_size * 8 > env.hs)
            return fail("preview 越过句柄流起点");
        br.SeekBits(v->preview_start_bit + v->preview_size * 8);
        v->preview_end_bit = br.BitPosition();
        if (r2007_source) {
            v->insert_units = br.ReadBS();
            v->explodable = br.ReadB();
            v->block_scaling = static_cast<std::uint8_t>(br.ReadRC());
        }
        scalar_end = br.BitPosition();

        if (!r2007_source) {
            const std::int64_t delta = env.hs - scalar_end;
            const bool closed = source == DwgVersion::kAc1015 ? (delta >= 0 && delta <= 8)
                                                              : (delta == 0);
            if (!closed)
                return fail("数据区停点不闭合（尾段末距句柄流起点 " +
                            std::to_string(delta) + " 位）");
            return true;
        }
        StringRegionSpan span;
        std::string span_why;
        if (!TryReadStringRegionSpan(data, env.hs, &span, &span_why))
            return fail("集中串区定位失败（" + span_why + "）");
        if (!span.has_strings)
            return fail("R2007+ BLOCK_HEADER 无串页脚（has_strings=0，名字无承载）");
        if (scalar_end != span.stream_start)
            return fail("标量停点未恰落串区起点（Δ=" + std::to_string(scalar_end - span.stream_start) +
                        " 位）");
        std::vector<std::string> strings;
        std::int64_t end = 0;
        if (!ReadTuStrings(data, span.stream_start, span.footer_start, 3, &strings, &end, &span_why))
            return fail("串区三枚 TU 解不动（" + span_why + "）");
        if (end != span.footer_start)
            return fail("串区未被三枚 TU 恰好解释完（形制不符）");
        v->name = strings[0];
        v->xref_pname = strings[1];
        v->description = strings[2];
        if (v->name.empty()) return fail("BLOCK_HEADER 名字为空（串区无名字）");
        return true;
    } catch (const io::BitStreamError& ex) {
        return fail(std::string("数据区解不动（") + ex.what() + "）");
    }
}

}

NamedObjectFrame ReencodeBlockHeaderCrossR2007(
    std::span<const std::uint8_t> data, const FrameEnvelope& env, DwgVersion source,
    const format::TargetShape& dst,
    const std::vector<std::pair<std::uint64_t, std::uint32_t>>* handle_map,
    const ObjectHead& head) {
    const auto refuse = [&](const std::string& reason) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head, reason);
    };
    const bool src_r2007 = IsR2007Plus(source);

    BlockCrossValues v;
    std::string why;
    if (!ReadBlockCrossValues(data, env, source, src_r2007, head.body_start_bit, &v, &why))
        return refuse(why);

    if (src_r2007 && !dst.r2007_plus && v.xref_resolved != 0)
        return refuse("R2007+ xref_resolved≠0 降档为三字段（ref/dep 语义未取证），不猜 xref 标志");
    if (!src_r2007 && dst.r2007_plus && v.xref_dep)
        return refuse("pre-R2007 xref_dep=1 在 R2007+ 无承载槽（不静默丢）");
    if (dst.r2007_plus) {
        if (!TuCentralFits(v.name) || !TuCentralFits(v.xref_pname) ||
            !TuCentralFits(v.description))
            return refuse("串超出 TU/BS 长度域");
    } else {
        if (!TvInlineFits(v.name) || !TvInlineFits(v.xref_pname) ||
            !TvInlineFits(v.description))
            return refuse("串超出 TV/BS 长度域");
    }

    io::HandleReference parent;
    io::HandleReference block_begin;
    std::vector<std::uint64_t> owned;
    io::HandleReference chain_first;
    io::HandleReference chain_last;
    HandleStreamHead hs_head;
    std::vector<io::HandleReference> rest;
    std::int64_t hs_src_end = env.hs;
    try {
        io::BitReader hb(data);
        hb.SeekBits(env.hs);
        ReadHandleStreamHead(hb, source, head, &hs_head);
        parent = hb.ReadHandle();
        block_begin = hb.ReadHandle();
        if (parent.code != 3 && parent.code != 5)
            return refuse("句柄流形不符（父槽非 code3/5）");
        if (block_begin.code != 3)
            return refuse("句柄流形不符（BLOCK_BEGIN 槽非 code3）");
        if (IsR2004Plus(source)) {
            owned.reserve(static_cast<std::size_t>(v.num_owned));
            for (std::int64_t i = 0; i < v.num_owned; ++i) {
                const auto ref = hb.ReadHandle();
                if (ref.code != 3)
                    return refuse("owned 向量形不符（成员槽非 code3）");
                owned.push_back(ref.value);
            }
        } else {
            chain_first = hb.ReadHandle();
            chain_last = hb.ReadHandle();
            if (chain_first.code != 4 || chain_last.code != 4)
                return refuse("R2000 first/last 槽非 code4（链头形不符）");
        }
        ReadHandleStreamRest(hb, (env.frame_end - 2) * 8, &rest, &hs_src_end);
    } catch (const io::BitStreamError& ex) {
        return refuse(std::string("句柄流解不动（") + ex.what() + "）");
    }

    if (!IsR2004Plus(source) && dst.r2004_plus) {
        if (chain_first.value == 0 && chain_last.value == 0) {
            owned.clear();
        } else if (chain_first.value != 0 && chain_first.value == chain_last.value) {
            owned.push_back(chain_first.value);
        } else if (handle_map != nullptr && !handle_map->empty()) {
            std::string chain_why;
            if (!WalkBlockMemberChain(data, *handle_map, head.own.value, v.name, chain_first.value,
                                      chain_last.value, &owned, &chain_why)) {
                return refuse("R2000 块头多成员链走查失败（" + chain_why + "），不臆造成员");
            }
        } else {
            return refuse("R2000 块头 first/last 链非单成员（first=0x" + Hex64(chain_first.value) +
                          " last=0x" + Hex64(chain_last.value) +
                          "）且无对象流句柄映射——帧级无 owned 枚举，不臆造成员");
        }
        if (owned.size() > static_cast<std::size_t>(kMaxBlockOwned))
            return refuse("owned 向量枚数越界=" + std::to_string(owned.size()));
    }

    DedupeOwnedHandles(&owned);

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);
    if (!dst.r2007_plus) {
        WriteTvInline(body, v.name);
        body.WriteB(v.xref_ref);
        body.WriteBS(v.xref_resolved);
        body.WriteB(v.xref_dep);
    } else {
        body.WriteBS(v.xref_resolved);
    }
    body.WriteB(v.anonymous);
    body.WriteB(v.has_attrs);
    body.WriteB(v.blk_is_xref);
    body.WriteB(v.xref_overlaid);
    body.WriteB(v.xref_loaded);
    if (dst.r2004_plus)
        body.WriteBL(static_cast<std::uint32_t>(owned.size()));
    body.Write3BD(v.base_x, v.base_y, v.base_z);
    if (!dst.r2007_plus) WriteTvInline(body, v.xref_pname);
    for (const auto m : v.insert_marks) body.WriteRC(m);
    body.WriteRC(0);
    if (!dst.r2007_plus) WriteTvInline(body, v.description);
    body.WriteBL(static_cast<std::uint32_t>(v.preview_size));
    body.CopyBitsFrom(data, v.preview_start_bit, v.preview_end_bit - v.preview_start_bit);

    NamedObjectFrame out;
    out.raw_type_code = env.raw_type_code;
    out.canonical_type_code = env.canonical_type_code;
    out.own_handle = head.own.value;

    if (dst.r2007_plus) {
        body.WriteBS(v.insert_units);
        body.WriteB(v.explodable);
        body.WriteRC(v.block_scaling);
        const StringRegionWrite region =
            EmitStringRegion(body, {v.name, v.xref_pname, v.description});
        if (region.hs_local < 0) return refuse("串区重发不可表达（位长越界）");
        WriteHandleStreamHead(body, hs_head, head, dst);
        body.WriteHandleRef(parent.code, parent.value);
        body.WriteHandleRef(block_begin.code, block_begin.value);
        for (const auto h : owned) body.WriteHandleRef(3, h);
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

    const std::int64_t hs_local = body.BitPosition();
    WriteHandleStreamHead(body, hs_head, head, dst);
    body.WriteHandleRef(parent.code, parent.value);
    body.WriteHandleRef(block_begin.code, block_begin.value);
    if (dst.r2004_plus) {
        for (const auto h : owned) body.WriteHandleRef(3, h);
    } else {

        const std::uint64_t first = owned.empty() ? 0 : owned.front();
        const std::uint64_t last = owned.empty() ? 0 : owned.back();
        body.WriteHandleRef(4, first);
        body.WriteHandleRef(4, last);
    }
    for (const auto& r : rest) body.WriteHandleRef(r.code, r.value);
    CopyTailPadding(body, data, hs_src_end, env, source == dst.version);

    out.status = NamedObjectStatus::kReencoded;
    out.bytes = AssembleFrame(body, hs_local, dst.version);
    return out;
}

NamedObjectFrame ReencodeBlockHeaderFrame(std::span<const std::uint8_t> data,
                                          const FrameEnvelope& env, DwgVersion source,
                                          const format::TargetShape& dst,
                                          const std::vector<std::pair<std::uint64_t,
                                                                      std::uint32_t>>*
                                              handle_map) {
    ObjectHead head;
    std::string why;
    if (!TryParseObjectHead(data, env.body_bit, source, &head, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "公共头解不动（" + why + "）");
    if (source == dst.version)
        return IdentityFrame(data, env, env.raw_type_code, env.canonical_type_code,
                             head.own.value);
    if (IsR2007Plus(source) || dst.r2007_plus)
        return ReencodeBlockHeaderCrossR2007(data, env, source, dst, handle_map, head);

    BlockBodyWalk walk;
    std::string block_name;
    try {
        io::BitReader br(data);
        br.SeekBits(head.body_start_bit);
        block_name = br.ReadTV();
        if (block_name.empty())
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "BLOCK_HEADER 名字为空（位位置不符）");
        (void)br.ReadB();
        (void)br.ReadBS();
        (void)br.ReadB();
        for (int i = 0; i < 5; ++i) (void)br.ReadB();
        walk.flags_end = br.BitPosition();
        walk.num_owned_start = walk.flags_end;
        if (IsR2004Plus(source)) {
            walk.num_owned = br.ReadBL();
            if (walk.num_owned < 0 || walk.num_owned > kMaxBlockOwned)
                return Refuse(env.raw_type_code, env.canonical_type_code, head,
                              "num_owned 越界=" + std::to_string(walk.num_owned));
            walk.num_owned_end = br.BitPosition();
        } else {
            walk.num_owned_end = walk.flags_end;
        }
        (void)br.ReadBD(); (void)br.ReadBD(); (void)br.ReadBD();
        (void)br.ReadTV();
        std::int64_t inserts = 0;
        while (br.ReadRC() != 0) {
            if (++inserts > kMaxInserts)
                return Refuse(env.raw_type_code, env.canonical_type_code, head,
                              "num_inserts 越界（RC 循环未终止）");
        }
        (void)br.ReadTV();
        const std::int64_t preview = br.ReadBL();
        if (preview < 0 || preview > kMaxPreviewBytes)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "preview_size 越界=" + std::to_string(preview));
        for (std::int64_t i = 0; i < preview; ++i) (void)br.ReadRC();
        const std::int64_t delta = env.hs - br.BitPosition();
        if (delta < 0 || delta > 8)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "数据区停点不闭合（尾段末距句柄流起点 " + std::to_string(delta) +
                              " 位）");
    } catch (const io::BitStreamError& ex) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      std::string("数据区解不动（") + ex.what() + "）");
    }

    io::HandleReference parent;
    io::HandleReference block_begin;
    std::vector<std::uint64_t> owned;
    io::HandleReference chain_first;
    io::HandleReference chain_last;
    HandleStreamHead hs_head;
    std::vector<io::HandleReference> rest;
    std::int64_t hs_src_end = env.hs;
    try {
        io::BitReader hb(data);
        hb.SeekBits(env.hs);
        ReadHandleStreamHead(hb, source, head, &hs_head);
        parent = hb.ReadHandle();
        block_begin = hb.ReadHandle();
        if (parent.code != 3 && parent.code != 5)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "句柄流形不符（父槽非 code3/5）");
        if (block_begin.code != 3)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "句柄流形不符（BLOCK_BEGIN 槽非 code3）");
        if (IsR2004Plus(source)) {
            owned.reserve(static_cast<std::size_t>(walk.num_owned));
            for (std::int64_t i = 0; i < walk.num_owned; ++i) {
                const auto ref = hb.ReadHandle();
                if (ref.code != 3)
                    return Refuse(env.raw_type_code, env.canonical_type_code, head,
                                  "owned 向量形不符（成员槽非 code3）");
                owned.push_back(ref.value);
            }
        } else {
            chain_first = hb.ReadHandle();
            chain_last = hb.ReadHandle();
            if (chain_first.code != 4 || chain_last.code != 4)
                return Refuse(env.raw_type_code, env.canonical_type_code, head,
                              "R2000 first/last 槽非 code4（链头形不符）");
        }
        ReadHandleStreamRest(hb, (env.frame_end - 2) * 8, &rest, &hs_src_end);
    } catch (const io::BitStreamError& ex) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      std::string("句柄流解不动（") + ex.what() + "）");
    }

    if (!IsR2004Plus(source) && dst.r2004_plus) {
        if (chain_first.value == 0 && chain_last.value == 0) {
            owned.clear();
        } else if (chain_first.value != 0 && chain_first.value == chain_last.value) {
            owned.push_back(chain_first.value);
        } else if (handle_map != nullptr && !handle_map->empty()) {

            std::string chain_why;
            if (!WalkBlockMemberChain(data, *handle_map, head.own.value, block_name,
                                      chain_first.value, chain_last.value, &owned, &chain_why)) {
                return Refuse(env.raw_type_code, env.canonical_type_code, head,
                              "R2000 块头多成员链走查失败（" + chain_why + "），不臆造成员");
            }
        } else {
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "R2000 块头 first/last 链非单成员（first=0x" + Hex64(chain_first.value) +
                              " last=0x" + Hex64(chain_last.value) +
                              "）且无对象流句柄映射——帧级无 owned 枚举，不臆造成员");
        }
        if (owned.size() > static_cast<std::size_t>(kMaxBlockOwned))
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "owned 向量枚数越界=" + std::to_string(owned.size()));
    }

    DedupeOwnedHandles(&owned);

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);
    body.CopyBitsFrom(data, head.body_start_bit, walk.flags_end - head.body_start_bit);
    if (dst.r2004_plus) body.WriteBL(static_cast<std::uint32_t>(owned.size()));
    body.CopyBitsFrom(data, walk.num_owned_end, env.hs - walk.num_owned_end);
    const std::int64_t hs_local = body.BitPosition();
    WriteHandleStreamHead(body, hs_head, head, dst);
    body.WriteHandleRef(parent.code, parent.value);
    body.WriteHandleRef(block_begin.code, block_begin.value);
    if (dst.r2004_plus) {
        for (const auto v : owned) body.WriteHandleRef(3, v);
    } else {

        const std::uint64_t first = owned.empty() ? 0 : owned.front();
        const std::uint64_t last = owned.empty() ? 0 : owned.back();
        body.WriteHandleRef(4, first);
        body.WriteHandleRef(4, last);
    }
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

NamedObjectFrame ReencodeVportFrame(std::span<const std::uint8_t> data, const FrameEnvelope& env,
                                    DwgVersion source, const format::TargetShape& dst) {
    ObjectHead head;
    std::string why;
    if (!TryParseObjectHead(data, env.body_bit, source, &head, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "公共头解不动（" + why + "）");
    if (source == dst.version)
        return IdentityFrame(data, env, env.raw_type_code, env.canonical_type_code,
                             head.own.value);
    if (IsR2007Plus(source) || dst.r2007_plus)
        return ReencodeVportCrossR2007(data, env, source, dst, head);

    try {
        io::BitReader br(data);
        br.SeekBits(head.body_start_bit);
        if (br.ReadTV().empty())
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "VPORT 名字为空（位位置不符）");
        (void)br.ReadB();
        const std::int16_t resolved = br.ReadBS();
        (void)br.ReadB();
        if (resolved != 0 && resolved != 256)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "VPORT xref_resolved 越界=" + std::to_string(resolved));

        if (env.hs <= br.BitPosition())
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "数据区为空（句柄流起点未越过名字/xref 末）");
    } catch (const io::BitStreamError& ex) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      std::string("数据区解不动（") + ex.what() + "）");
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
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      std::string("句柄流解不动（") + ex.what() + "）");
    }

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);
    body.CopyBitsFrom(data, head.body_start_bit, env.hs - head.body_start_bit);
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

bool WalkBlockMemberChain(std::span<const std::uint8_t> objects,
                          const std::vector<std::pair<std::uint64_t, std::uint32_t>>& handle_map,
                          std::uint64_t header_handle, std::string_view header_name,
                          std::uint64_t first, std::uint64_t last,
                          std::vector<std::uint64_t>* members, std::string* why) {
    const auto fail = [why](std::string reason) {
        if (why != nullptr) *why = std::move(reason);
        return false;
    };
    if (members == nullptr) return fail("成员缓冲为空");
    members->clear();
    if (first == 0 || last == 0) return fail("链头/链尾为空引用");
    if (handle_map.empty()) return fail("对象流句柄映射为空");

    Diagnostics walk_diags;
    const auto walk = WalkObjects(objects, handle_map, DwgVersion::kAc1015, walk_diags);
    std::map<std::uint64_t, EntityChainLinks> links_by_handle;
    for (const auto& f : walk.frames) {
        const auto type = f.TypeCode();

        if (type <= 0 || type >= 500 || IsNamedObjectScopeCode(type) || type == 0x04 ||
            type == 0x05) {
            continue;
        }
        std::string link_why;
        const auto links = TryReadEntityChainLinks(objects, f, DwgVersion::kAc1015, &link_why);
        if (!links) continue;
        links_by_handle.emplace(f.Handle(), *links);
    }

    std::vector<std::uint64_t> chain;
    std::string chain_why;
    std::set<std::uint64_t> visited;
    std::uint64_t cur = first;
    while (true) {
        if (chain.size() >= static_cast<std::size_t>(kMaxBlockOwned)) {
            chain_why = "成员数越过 4096 上限";
            break;
        }
        if (!visited.insert(cur).second) {
            chain_why = "链上出现重复句柄（环）h=0x" + Hex64(cur);
            break;
        }
        const auto it = links_by_handle.find(cur);
        if (it == links_by_handle.end()) {
            chain_why = "链成员 h=0x" + Hex64(cur) + " 不在实体帧册（越界/链槽不可读）";
            break;
        }
        chain.push_back(cur);
        if (cur == last) break;
        if (!it->second.has_links || it->second.next_entity == 0) {
            chain_why = "链在 last 之前断（h=0x" + Hex64(cur) + " 的 no_links/空 next）";
            break;
        }
        cur = it->second.next_entity;
    }
    if (!chain.empty() && chain.back() == last) {
        *members = std::move(chain);
        return true;
    }

    std::vector<std::uint64_t> owned;
    for (const auto& f : walk.frames) {
        const auto hit = links_by_handle.find(f.Handle());
        if (hit == links_by_handle.end()) continue;
        const auto& links = hit->second;
        bool member = false;
        if (links.ent_mode == 0) {
            member = links.owner_entity == header_handle;
        } else if (links.ent_mode == 2) {
            member = header_name == "*Model_Space";
        } else if (links.ent_mode == 1) {
            member = header_name == "*Paper_Space";
        }
        if (member) owned.push_back(f.Handle());
    }
    const auto in_owned = [&owned](std::uint64_t h) {
        return std::find(owned.begin(), owned.end(), h) != owned.end();
    };
    if (!owned.empty() && in_owned(first) && in_owned(last)) {
        *members = std::move(owned);
        return true;
    }
    return fail("链走查失败（" + (chain_why.empty() ? std::string("链尾不合") : chain_why) +
                "），归属枚举亦不足（first/last 不在册）");
}

}
}
