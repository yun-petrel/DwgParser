#include "named_object_reencoder_internal.hpp"

#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"

#include "string_region_writer.hpp"

namespace dwg::core::objects {
namespace named_object_detail {

namespace {

struct DictionaryFields {
    std::int32_t num_items = 0;
    std::int16_t cloning = 0;
    std::uint8_t hard_owner = 0;
    std::uint8_t schema = 0;
    std::vector<std::string> strings;
};

bool ReadDictionaryFields(io::BitReader& br, std::int16_t canonical_type, DictionaryFields* out,
                          std::string* why) {
    try {
        if (canonical_type == kTypeDictionaryVar) {
            out->schema = br.ReadRC();
            out->num_items = 1;
            return true;
        }
        out->num_items = br.ReadBL();
        if (out->num_items < 0 || out->num_items > kMaxDictionaryItems) {
            *why = "num_items 越界=" + std::to_string(out->num_items);
            return false;
        }
        if (canonical_type == kTypeDictionaryWdflt && out->num_items < 1) {
            *why = "DICTIONARYWDFLT num_entries 须 ≥ 1";
            return false;
        }
        out->cloning = br.ReadBS();
        out->hard_owner = br.ReadRC();
        return true;
    } catch (const io::BitStreamError& ex) {
        *why = std::string("数据区解不动（") + ex.what() + "）";
        return false;
    }
}

bool ReadInlineDictionaryStrings(io::BitReader& br, std::int32_t count, std::int64_t hs,
                                 DictionaryFields* f, std::string* why) {
    try {
        f->strings.reserve(static_cast<std::size_t>(count));
        for (std::int32_t i = 0; i < count; ++i) f->strings.push_back(br.ReadTV());
        if (br.BitPosition() != hs) {
            *why = "数据区停点不闭合（末位未落句柄流起点）";
            return false;
        }
        return true;
    } catch (const io::BitStreamError& ex) {
        *why = std::string("内联串解不动（") + ex.what() + "）";
        return false;
    }
}

bool ReadDictionaryHandleStream(std::span<const std::uint8_t> data, std::int64_t hs,
                                DwgVersion source, const ObjectHead& head,
                                std::int32_t item_count, HandleStreamHead* out_head,
                                std::vector<io::HandleReference>* out_entries,
                                std::int64_t* src_end, std::string* why) {
    try {
        io::BitReader hb(data);
        hb.SeekBits(hs);
        ReadHandleStreamHead(hb, source, head, out_head);
        out_entries->reserve(static_cast<std::size_t>(item_count));
        for (std::int32_t i = 0; i < item_count; ++i) out_entries->push_back(hb.ReadHandle());
        *src_end = hb.BitPosition();
        return true;
    } catch (const io::BitStreamError& ex) {
        *why = std::string("句柄流解不动（") + ex.what() + "）";
        return false;
    }
}

NamedObjectFrame MakeDictionaryFrame(io::BitWriter&& body, std::int64_t hs_local,
                                     const FrameEnvelope& env, DwgVersion target,
                                     std::uint64_t own) {
    NamedObjectFrame out;
    out.status = NamedObjectStatus::kReencoded;
    out.bytes = AssembleFrame(body, hs_local, target);
    out.raw_type_code = env.raw_type_code;
    out.canonical_type_code = env.canonical_type_code;
    out.own_handle = own;
    return out;
}

NamedObjectFrame ReencodeDictionaryViaStringRegion(std::span<const std::uint8_t> data,
                                                   const FrameEnvelope& env, DwgVersion source,
                                                   const format::TargetShape& dst,
                                                   const ObjectHead& head,
                                                   const std::vector<std::pair<std::uint64_t,
                                                                               std::uint32_t>>*
                                                       handle_map,
                                                   const std::set<std::uint64_t>*
                                                       neutralized_handles) {
    const auto refuse = [&](const std::string& reason) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head, reason);
    };
    const bool src_central = IsR2007Plus(source);

    StringRegionSpan region;
    std::int64_t scalar_stop = env.hs;
    if (src_central) {
        if (!TryReadStringRegionSpan(data, env.hs, &region, nullptr))
            return refuse("R2007+ 串区定位失败（帧尾三元组不自洽）");
        scalar_stop = region.has_strings ? region.stream_start : env.hs - 1;
    }

    DictionaryFields f;
    std::string why;
    io::BitReader br(data);
    br.SeekBits(head.body_start_bit);
    if (!ReadDictionaryFields(br, env.canonical_type_code, &f, &why)) return refuse(why);

    if (src_central && region.has_strings) {

        if (br.BitPosition() != scalar_stop)
            return refuse("数据区停点不闭合（末位未落串区起点）");
        std::int64_t end = 0;
        if (!ReadTuStrings(data, region.stream_start, region.footer_start,
                           static_cast<std::size_t>(f.num_items), &f.strings, &end, nullptr))
            return refuse("串区 TU 解不动");
        if (end != region.footer_start)
            return refuse("串区未被 TU 恰好解释完（形制不符）");
        if (f.num_items == 0) return refuse("has_strings=1 却无串（形制不符）");
    } else if (src_central) {

        if (br.BitPosition() != scalar_stop)
            return refuse("数据区停点不闭合（末位未落尾位）");
        try {
            if (br.ReadB()) return refuse("尾位 has_strings=1 却无串区（帧式不符）");
        } catch (const io::BitStreamError& ex) {
            return refuse(std::string("尾位解不动（") + ex.what() + "）");
        }
        if (f.num_items != 0)
            return refuse("has_strings=0 却声明 " + std::to_string(f.num_items) +
                          " 枚串（位值与数据区矛盾）");
    } else {

        if (!ReadInlineDictionaryStrings(br, f.num_items, env.hs, &f, &why)) return refuse(why);
    }

    HandleStreamHead hs_head;
    std::vector<io::HandleReference> entries;
    std::int64_t hs_src_end = env.hs;
    const std::int32_t item_count =
        env.canonical_type_code == kTypeDictionaryVar ? 0 : f.num_items;
    if (!ReadDictionaryHandleStream(data, env.hs, source, head, item_count, &hs_head, &entries,
                                    &hs_src_end, &why))
        return refuse(why);

    if (env.canonical_type_code != kTypeDictionaryVar && !entries.empty()) {
        std::vector<io::HandleReference> kept_entries;
        std::vector<std::string> kept_strings;
        for (std::size_t i = 0; i < entries.size(); ++i) {
            const std::uint64_t target_handle = entries[i].Resolve(head.own.value);
            bool erased = false;

            if (neutralized_handles != nullptr &&
                neutralized_handles->count(target_handle) != 0) {
                erased = true;
            }
            if (handle_map != nullptr) {
                for (const auto& entry : *handle_map) {
                    if (entry.first != target_handle) continue;
                    std::size_t consumed = 0;
                    std::uint32_t size = 0;
                    {

                        std::uint32_t r = 0;
                        std::size_t p = entry.second;
                        bool ok = false;
                        for (int shift = 0; shift <= 15; shift += 15) {
                            if (p + 2 > data.size()) break;
                            const std::uint16_t w = static_cast<std::uint16_t>(
                                data[p] | (data[p + 1] << 8));
                            p += 2;
                            if ((w & 0x8000) == 0) {
                                r |= static_cast<std::uint32_t>(w) << shift;
                                consumed = p - entry.second;
                                size = r;
                                ok = true;
                                break;
                            }
                            r |= static_cast<std::uint32_t>(w & 0x7FFF) << shift;
                        }
                        if (ok && size == 0) {
                            erased = true;
                        } else if (ok &&
                                   static_cast<std::uint16_t>(dst.version) <
                                       static_cast<std::uint16_t>(DwgVersion::kAc1027)) {

                            try {
                                io::BitReader tb(data);
                                tb.SeekBits(static_cast<std::int64_t>(entry.second + consumed) * 8);
                                std::int16_t t = 0;
                                if (IsR2010Plus(source)) {
                                    (void)tb.ReadUMC();
                                    t = tb.ReadBOT();
                                } else {
                                    t = tb.ReadBS();
                                }
                                if (t == 499) erased = true;
                            } catch (const io::BitStreamError&) {
                            }
                        }
                    }
                    break;
                }
            }

            if (std::getenv("DWG_T1101_DICT_TRACE") != nullptr) {
                std::fprintf(stderr, "t1101 dict h=%llX entry target=0x%llX erased=%d\n",
                             static_cast<unsigned long long>(head.own.value),
                             static_cast<unsigned long long>(target_handle), erased ? 1 : 0);
            }
            if (!erased && dst.version == DwgVersion::kAc1021 && i < f.strings.size() &&
                (f.strings[i] == "ACAD_IMAGE_VARS" || f.strings[i] == "TCH_DBCONFIG")) {

                erased = true;
            }
            if (erased) continue;
            kept_entries.push_back(entries[i]);
            if (i < f.strings.size()) kept_strings.push_back(f.strings[i]);
        }
        if (kept_entries.size() != entries.size()) {
            entries = std::move(kept_entries);
            f.strings = std::move(kept_strings);
            f.num_items = static_cast<std::int32_t>(entries.size());
        }
    }

    if (dst.r2007_plus) {
        io::BitWriter body;
        BeginBody(body, env.raw_type_code, dst.version);
        WriteObjectHead(body, data, head, source, dst);
        if (env.canonical_type_code == kTypeDictionaryVar) {
            body.WriteRC(f.schema);
        } else {
            body.WriteBL(static_cast<std::uint32_t>(f.num_items));
            body.WriteBS(f.cloning);
            body.WriteRC(f.hard_owner);
        }
        const StringRegionWrite region_out = EmitStringRegion(body, f.strings);
        if (region_out.hs_local < 0) return refuse("串区重发不可表达（位长越界）");
        WriteHandleStreamHead(body, hs_head, head, dst);
        for (const auto& e : entries) body.WriteHandleRef(e.code, e.value);
        CopyTailPadding(body, data, hs_src_end, env, source == dst.version);
        std::string check_why;
        std::vector<std::uint8_t> bytes = AssembleFrameChecked(body, region_out, dst.version,
                                                               &check_why);
        if (bytes.empty()) return refuse("装壳自证失败（" + check_why + "）");
        NamedObjectFrame out;
        out.status = NamedObjectStatus::kReencoded;
        out.bytes = std::move(bytes);
        out.raw_type_code = env.raw_type_code;
        out.canonical_type_code = env.canonical_type_code;
        out.own_handle = head.own.value;
        return out;
    }

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);
    if (env.canonical_type_code == kTypeDictionaryVar) {
        body.WriteRC(f.schema);
        body.WriteTV(f.strings.empty() ? std::string_view{} : std::string_view(f.strings.front()),
                     false);
    } else {
        body.WriteBL(static_cast<std::uint32_t>(f.num_items));
        body.WriteBS(f.cloning);
        body.WriteRC(f.hard_owner);
        for (const auto& key : f.strings) body.WriteTV(key, false);
    }
    const std::int64_t hs_local = body.BitPosition();
    WriteHandleStreamHead(body, hs_head, head, dst);
    for (const auto& e : entries) body.WriteHandleRef(e.code, e.value);
    CopyTailPadding(body, data, hs_src_end, env, source == dst.version);
    return MakeDictionaryFrame(std::move(body), hs_local, env, dst.version, head.own.value);
}

}

NamedObjectFrame ReencodeDictionaryFrame(std::span<const std::uint8_t> data,
                                        const FrameEnvelope& env, DwgVersion source,
                                        const format::TargetShape& dst,
                                        const std::vector<std::pair<std::uint64_t,
                                                                    std::uint32_t>>*
                                            handle_map,
                                        const std::set<std::uint64_t>* neutralized_handles) {
    ObjectHead head;
    std::string why;
    if (!TryParseObjectHead(data, env.body_bit, source, &head, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "公共头解不动（" + why + "）");
    if (source == dst.version)
        return IdentityFrame(data, env, env.raw_type_code, env.canonical_type_code,
                             head.own.value);
    if (IsR2007Plus(source) || dst.r2007_plus)
        return ReencodeDictionaryViaStringRegion(data, env, source, dst, head, handle_map,
                                                 neutralized_handles);

    io::BitReader br(data);
    br.SeekBits(head.body_start_bit);
    DictionaryFields f;
    if (!ReadDictionaryFields(br, env.canonical_type_code, &f, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head, why);
    if (!ReadInlineDictionaryStrings(br, f.num_items, env.hs, &f, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head, why);

    HandleStreamHead hs_head;
    std::vector<io::HandleReference> entries;
    std::int64_t hs_src_end = env.hs;
    const std::int32_t item_count =
        env.canonical_type_code == kTypeDictionaryVar ? 0 : f.num_items;
    if (!ReadDictionaryHandleStream(data, env.hs, source, head, item_count, &hs_head, &entries,
                                    &hs_src_end, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head, why);

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);
    body.CopyBitsFrom(data, head.body_start_bit, env.hs - head.body_start_bit);
    const std::int64_t hs_local = body.BitPosition();
    WriteHandleStreamHead(body, hs_head, head, dst);
    for (const auto& e : entries) body.WriteHandleRef(e.code, e.value);
    CopyTailPadding(body, data, hs_src_end, env, source == dst.version);
    return MakeDictionaryFrame(std::move(body), hs_local, env, dst.version, head.own.value);
}

NamedObjectFrame ReencodePlaceholderFrame(std::span<const std::uint8_t> data,
                                         const FrameEnvelope& env, DwgVersion source,
                                         const format::TargetShape& dst) {
    ObjectHead head;
    std::string why;
    if (!TryParseObjectHead(data, env.body_bit, source, &head, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "公共头解不动（" + why + "）");
    std::int64_t data_end = head.body_start_bit;
    if (IsR2007Plus(source) && data_end == env.hs - 1) {
        io::BitReader br(data);
        br.SeekBits(data_end);
        if (br.ReadB())
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "尾位 has_strings=1 却无串区（帧式不符）");
        data_end = br.BitPosition();
    }
    if (data_end != env.hs)
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "公共头后仍有自有字段（停点不闭合）");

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
    if (dst.r2007_plus) body.WriteB(false);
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
