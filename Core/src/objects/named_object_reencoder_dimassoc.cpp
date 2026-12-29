#include "named_object_reencoder_internal.hpp"

#include <string>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "edit_ops_strings.hpp"
#include "string_region_writer.hpp"

namespace dwg::core::objects {
namespace named_object_detail {
namespace {

constexpr std::int64_t kMaxDimHandleRefs = 64;
constexpr std::size_t kMaxDimRefs = 7;

struct RefFields {
    std::string class_name;
    std::uint8_t osnap_type = 0;
    std::uint32_t num_xrefs = 0;
    std::uint32_t main_subent_type = 0;
    std::int64_t main_gs_marker = 0;
    std::uint32_t num_xref_paths = 0;
    std::vector<std::string> xref_paths;
    double osnap_distance = 0.0;
    double osnap_x = 0.0;
    double osnap_y = 0.0;
    double osnap_z = 0.0;
    std::uint32_t num_intersect_obj = 0;
    std::uint32_t intersect_subent_type = 0;
    std::int64_t intersect_gs_marker = 0;
    std::uint32_t num_intersec_paths = 0;
    std::vector<std::string> intersec_paths;
    bool has_last_pt_ref = false;
};

bool ReadBdChecked(io::BitReader& br, double* out) {
    const double v = br.ReadBD();
    if (v != v || v > 1e308 || v < -1e308) return false;
    *out = v;
    return true;
}

bool MaskMatchesRefCount(std::int64_t associativity, const std::vector<RefFields>& refs) {
    std::size_t bits = 0;
    for (int r = 0; r < 6; ++r)
        if (((associativity >> r) & 1) != 0) ++bits;
    if (refs.size() == bits) return true;
    if (refs.size() == bits + 1 && bits > 0) return refs[bits - 1].has_last_pt_ref;
    return false;
}

void WriteRefNumeric(io::BitWriter& body, const RefFields& r) {
    body.WriteRC(r.osnap_type);
    body.WriteBL(r.num_xrefs);
    if (r.osnap_type != 0) {
        body.WriteBL(r.main_subent_type);
        body.WriteBL(static_cast<std::uint32_t>(r.main_gs_marker));
        body.WriteBL(r.num_xref_paths);
    }
    body.WriteBD(r.osnap_distance);
    body.WriteBD(r.osnap_x);
    body.WriteBD(r.osnap_y);
    body.WriteBD(r.osnap_z);
    if (r.osnap_type == 6 || r.osnap_type == 11) {
        body.WriteBL(r.num_intersect_obj);
        body.WriteBL(r.intersect_subent_type);
        body.WriteBL(static_cast<std::uint32_t>(r.intersect_gs_marker));
        body.WriteBL(r.num_intersec_paths);
    }
    body.WriteB(r.has_last_pt_ref);
}

void WriteRefInline(io::BitWriter& body, const RefFields& r) {
    WriteTvInline(body, r.class_name);
    body.WriteRC(r.osnap_type);
    body.WriteBL(r.num_xrefs);
    if (r.osnap_type != 0) {
        body.WriteBL(r.main_subent_type);
        body.WriteBL(static_cast<std::uint32_t>(r.main_gs_marker));
        body.WriteBL(r.num_xref_paths);
        for (const auto& p : r.xref_paths) WriteTvInline(body, p);
    }
    body.WriteBD(r.osnap_distance);
    body.WriteBD(r.osnap_x);
    body.WriteBD(r.osnap_y);
    body.WriteBD(r.osnap_z);
    if (r.osnap_type == 6 || r.osnap_type == 11) {
        body.WriteBL(r.num_intersect_obj);
        body.WriteBL(r.intersect_subent_type);
        body.WriteBL(static_cast<std::uint32_t>(r.intersect_gs_marker));
        body.WriteBL(r.num_intersec_paths);
        for (const auto& p : r.intersec_paths) WriteTvInline(body, p);
    }
    body.WriteB(r.has_last_pt_ref);
}

std::vector<std::string> FlattenStrings(const std::vector<RefFields>& refs) {
    std::vector<std::string> out;
    for (const auto& r : refs) {
        out.push_back(r.class_name);
        for (const auto& p : r.xref_paths) out.push_back(p);
        for (const auto& p : r.intersec_paths) out.push_back(p);
    }
    return out;
}

bool ReadRefs(std::span<const std::uint8_t> data, const FrameEnvelope& env, DwgVersion source,
              const ObjectHead& head, std::int64_t* associativity, bool* trans_space,
              std::uint8_t* rotated_type, std::vector<RefFields>* refs, std::string* why) {
    const auto fail = [why](std::string reason) {
        *why = std::move(reason);
        return false;
    };
    const bool central = IsR2007Plus(source);
    StringRegionSpan span;
    if (central) {

        if (!TryReadStringRegionSpan(data, env.hs, &span, why))
            return fail(std::string("R2007+ 串区位形不闭合（") + *why + "）");
        if (!span.has_strings)
            return fail("R2007+ 无集中串区（has_strings=0，读侧同判帧式不符）");
    }
    const std::int64_t numeric_end = central ? span.stream_start : env.hs;
    try {
        io::BitReader br(data);
        br.SeekBits(head.body_start_bit);
        *associativity = br.ReadBL();
        if (*associativity <= 0 || *associativity > 0x3F)
            return fail("associativity 越界=" + std::to_string(*associativity));
        *trans_space = br.ReadB();
        *rotated_type = br.ReadRC();
        while (br.BitPosition() < numeric_end) {
            if (refs->size() >= kMaxDimRefs)
                return fail("关联点逾 " + std::to_string(kMaxDimRefs) + " 枚");
            RefFields r;
            if (!central) {
                r.class_name = br.ReadTV();
                if (r.class_name.empty())
                    return fail("ref[" + std::to_string(refs->size()) + "] 类名空串");
                r.osnap_type = br.ReadRC();
                r.num_xrefs = static_cast<std::uint32_t>(br.ReadBL());
                if (r.num_xrefs > kMaxDimHandleRefs)
                    return fail("ref[" + std::to_string(refs->size()) + "] num_xrefs 越界");
                if (r.osnap_type != 0) {
                    r.main_subent_type = static_cast<std::uint32_t>(br.ReadBL());
                    r.main_gs_marker = br.ReadBL();
                    const std::int32_t nx = br.ReadBL();
                    if (nx < 0 || nx > kMaxDimHandleRefs)
                        return fail("ref[" + std::to_string(refs->size()) + "] num_xrefpaths 越界");
                    r.num_xref_paths = static_cast<std::uint32_t>(nx);
                    for (std::int32_t i = 0; i < nx; ++i) {
                        std::string p = br.ReadTV();
                        if (p.empty())
                            return fail("ref[" + std::to_string(refs->size()) + "] xrefpath 空串");
                        r.xref_paths.push_back(std::move(p));
                    }
                }
            } else {
                r.osnap_type = br.ReadRC();
                r.num_xrefs = static_cast<std::uint32_t>(br.ReadBL());
                if (r.num_xrefs > kMaxDimHandleRefs)
                    return fail("ref[" + std::to_string(refs->size()) + "] num_xrefs 越界");
                if (r.osnap_type != 0) {
                    r.main_subent_type = static_cast<std::uint32_t>(br.ReadBL());
                    r.main_gs_marker = br.ReadBL();
                    const std::int32_t nx = br.ReadBL();
                    if (nx < 0 || nx > kMaxDimHandleRefs)
                        return fail("ref[" + std::to_string(refs->size()) + "] num_xrefpaths 越界");
                    r.num_xref_paths = static_cast<std::uint32_t>(nx);
                }
            }
            if (!ReadBdChecked(br, &r.osnap_distance) || !ReadBdChecked(br, &r.osnap_x) ||
                !ReadBdChecked(br, &r.osnap_y) || !ReadBdChecked(br, &r.osnap_z))
                return fail("ref[" + std::to_string(refs->size()) + "] BD 非法值（NaN/Inf）");
            if (r.osnap_type == 6 || r.osnap_type == 11) {
                r.num_intersect_obj = static_cast<std::uint32_t>(br.ReadBL());
                r.intersect_subent_type = static_cast<std::uint32_t>(br.ReadBL());
                r.intersect_gs_marker = br.ReadBL();
                const std::int32_t ny = br.ReadBL();
                if (r.num_intersect_obj > kMaxDimHandleRefs || ny < 0 ||
                    ny > kMaxDimHandleRefs)
                    return fail("ref[" + std::to_string(refs->size()) +
                                "] num_intersec_xrefpaths 越界");
                r.num_intersec_paths = static_cast<std::uint32_t>(ny);
                if (!central) {
                    for (std::int32_t i = 0; i < ny; ++i) {
                        std::string p = br.ReadTV();
                        if (p.empty())
                            return fail("ref[" + std::to_string(refs->size()) +
                                        "] intersecpath 空串");
                        r.intersec_paths.push_back(std::move(p));
                    }
                }
            }
            r.has_last_pt_ref = br.ReadB();
            refs->push_back(std::move(r));
            if (br.BitPosition() > numeric_end)
                return fail("数值区越过" + std::string(central ? "串区起点" : "句柄流起点"));
        }
        if (br.BitPosition() != numeric_end)
            return fail("数值区停点不闭合（末位未落" +
                        std::string(central ? "串区起点" : "句柄流起点") + "）");
    } catch (const io::BitStreamError& ex) {
        return fail(std::string("数据区解不动（") + ex.what() + "）");
    }
    if (refs->empty()) return fail("无关联点");
    if (!central) return true;

    std::size_t count = 0;
    for (const auto& r : *refs) count += 1 + r.num_xref_paths + r.num_intersec_paths;
    std::vector<std::string> strings;
    strings.resize(count);
    std::int64_t end = 0;
    if (!ReadTuStrings(data, span.stream_start, span.footer_start, count, &strings, &end, why))
        return fail(std::string("集中串区解不动（") + *why + "）");
    if (end != span.footer_start)
        return fail("集中串区未被 TU 恰好解释完（形制不符）");
    std::size_t cursor = 0;
    for (auto& r : *refs) {
        if (cursor >= strings.size()) return fail("串序越界（枚数不符）");
        r.class_name = strings[cursor++];
        if (r.class_name.empty()) return fail("集中串区类名空串");
        for (std::uint32_t i = 0; i < r.num_xref_paths; ++i) {
            if (cursor >= strings.size()) return fail("xrefpath 串序越界");
            r.xref_paths.push_back(strings[cursor++]);
        }
        for (std::uint32_t i = 0; i < r.num_intersec_paths; ++i) {
            if (cursor >= strings.size()) return fail("intersecpath 串序越界");
            r.intersec_paths.push_back(strings[cursor++]);
        }
    }
    if (cursor != strings.size()) return fail("串未恰好分完（枚数不符）");
    return true;
}

}

NamedObjectFrame ReencodeDimAssocFrame(std::span<const std::uint8_t> data, const FrameEnvelope& env,
                                      DwgVersion source, const format::TargetShape& dst) {
    ObjectHead head;
    std::string why;
    if (!TryParseObjectHead(data, env.body_bit, source, &head, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "公共头解不动（" + why + "）");

    if (source == dst.version)
        return IdentityFrame(data, env, env.raw_type_code, env.canonical_type_code,
                             head.own.value);

    if (!IsR2007Plus(source) && !dst.r2007_plus) {
        try {
            io::BitReader br(data);
            br.SeekBits(head.body_start_bit);
            const std::int32_t associativity = br.ReadBL();
            if (associativity <= 0 || associativity > 0x3F)
                return Refuse(env.raw_type_code, env.canonical_type_code, head,
                              "associativity 越界=" + std::to_string(associativity) +
                                  "（帧形与源档不符，不硬搬）");
        } catch (const io::BitStreamError& ex) {
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          std::string("关联标量解不动（") + ex.what() + "）");
        }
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
        CopyTailPadding(body, data, hs_src_end, env, false);
        NamedObjectFrame out;
        out.status = NamedObjectStatus::kReencoded;
        out.bytes = AssembleFrame(body, hs_local, dst.version);
        out.raw_type_code = env.raw_type_code;
        out.canonical_type_code = env.canonical_type_code;
        out.own_handle = head.own.value;
        return out;
    }

    std::int64_t associativity = 0;
    bool trans_space = false;
    std::uint8_t rotated_type = 0;
    std::vector<RefFields> refs;
    std::string parse_why;
    if (!ReadRefs(data, env, source, head, &associativity, &trans_space, &rotated_type, &refs,
                  &parse_why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "跨 R2007 界解不动（" + parse_why + "）");

    if (!dst.r2007_plus && !MaskMatchesRefCount(associativity, refs))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "掩码与关联点枚数不符（associativity=" + std::to_string(associativity) +
                          " refs=" + std::to_string(refs.size()) + "）");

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
    body.WriteBL(static_cast<std::uint32_t>(associativity));
    body.WriteB(trans_space);
    body.WriteRC(rotated_type);
    NamedObjectFrame out;
    if (dst.r2007_plus) {
        for (const auto& r : refs) WriteRefNumeric(body, r);
        const StringRegionWrite region = EmitStringRegion(body, FlattenStrings(refs));
        if (region.hs_local < 0)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "集中串区重发不可表达（位长越界）");
        WriteHandleStreamHead(body, hs_head, head, dst);
        for (const auto& r : rest) body.WriteHandleRef(r.code, r.value);
        CopyTailPadding(body, data, hs_src_end, env, false);
        std::string assemble_why;
        std::vector<std::uint8_t> bytes = AssembleFrameChecked(body, region, dst.version,
                                                               &assemble_why);
        if (bytes.empty())
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "装壳自证失败（" + assemble_why + "）");
        out.bytes = std::move(bytes);
    } else {

        for (const auto& r : refs) WriteRefInline(body, r);
        const std::int64_t hs_local = body.BitPosition();
        WriteHandleStreamHead(body, hs_head, head, dst);
        for (const auto& r : rest) body.WriteHandleRef(r.code, r.value);
        CopyTailPadding(body, data, hs_src_end, env, false);
        out.bytes = AssembleFrame(body, hs_local, dst.version);
    }
    out.status = NamedObjectStatus::kReencoded;
    out.raw_type_code = env.raw_type_code;
    out.canonical_type_code = env.canonical_type_code;
    out.own_handle = head.own.value;
    return out;
}

}
}
