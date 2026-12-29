#include "dwg/core/objects/object_stream_edit.hpp"

#include <algorithm>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "dwg/core/compression/crc.hpp"
#include "dwg/core/format/container_r2000.hpp"
#include "dwg/core/format/container_r2004.hpp"
#include "dwg/core/format/container_r2007.hpp"
#include "dwg/core/format/r2000_stream_rebuild.hpp"
#include "dwg/core/objects/entity_common_section.hpp"
#include "dwg/core/objects/handle_map.hpp"
#include "dwg/core/objects/mleader_context_carry.hpp"
#include "dwg/core/objects/object_rescan.hpp"

namespace dwg::core::objects {
namespace {

std::string Hex64(std::uint64_t v) {
    static const char* kD = "0123456789ABCDEF";
    std::string s;
    do { s.insert(s.begin(), kD[v & 0xF]); v >>= 4; } while (v != 0);
    return s;
}

std::int16_t ParseFrameEnvelope(std::span<const std::uint8_t> buf, std::size_t start,
                                bool r2010_plus, std::int64_t* type_end_out,
                                std::size_t* frame_end_out) {
    std::size_t p = start;
    std::uint32_t size = 0;
    for (int shift = 0; shift <= 15; shift += 15) {
        if (p + 2 > buf.size()) return -1;
        const std::uint16_t w = static_cast<std::uint16_t>(buf[p] | (buf[p + 1] << 8));
        p += 2;
        if ((w & 0x8000) == 0) {
            size |= static_cast<std::uint32_t>(w) << shift;
            break;
        }
        size |= static_cast<std::uint32_t>(w & 0x7FFF) << shift;
    }
    if (size == 0) return -1;
    if (r2010_plus) {
        for (int i = 0; i < 10; ++i) {
            if (p >= buf.size()) return -1;
            if ((buf[p++] & 0x80) == 0) break;
        }
    }
    io::BitReader br(buf, p);
    const std::int16_t code = r2010_plus ? br.ReadBOT() : br.ReadBS();
    if (type_end_out != nullptr) *type_end_out = br.BitPosition();
    if (frame_end_out != nullptr) *frame_end_out = p + size + 2;
    return code;
}

bool ApplyEditsToBuffer(std::span<const std::uint8_t> buffer,
                        std::vector<std::uint32_t> frame_starts, DwgVersion version,
                        const GeometryEditMap& edits, Diagnostics& diags,
                        ObjectStreamEditResult* out,
                        const dwg::core::format::ClassTable* classes = nullptr) {
    std::sort(frame_starts.begin(), frame_starts.end());
    frame_starts.erase(std::unique(frame_starts.begin(), frame_starts.end()),
                       frame_starts.end());

    std::vector<std::uint8_t> buf(buffer.begin(), buffer.end());
    out->total_frames = static_cast<int>(frame_starts.size());
    for (const std::uint32_t start : frame_starts) {
        if (static_cast<std::size_t>(start) + 2 > buf.size()) continue;

        EntityCommonSection sec;
        std::string why;
        if (!TryParseEntityCommonSection(buf, start, version, &sec, &why)) continue;
        if (edits.find(sec.own.value) == edits.end()) continue;
        auto re = ReencodeEntityFrame(buf, start, version, diags, &edits, classes);
        if (!re) {

            diags.Warn("对象流编辑: 句柄 0x" + Hex64(sec.own.value) +
                       " 的编辑未能应用（帧重编码失败）");
            return false;
        }
        if (re->edited) {

            if (re->bytes.size() > buf.size() - start) {
                diags.Warn("对象流编辑: 改后帧越出缓冲");
                return false;
            }
            std::copy(re->bytes.begin(), re->bytes.end(), buf.begin() + start);
            ++out->edited_frames;
            out->edited_handles.push_back(re->handle);
        }
    }
    out->content = std::move(buf);
    return true;
}

bool ReadUmcPage(std::span<const std::uint8_t> d, std::size_t& pos, std::uint64_t& out) {
    std::uint32_t r = 0;
    for (int shift = 0; shift <= 49; shift += 7) {
        if (pos >= d.size()) return false;
        const std::uint8_t b = d[pos++];
        const int bounded = std::min(shift, 24);
        if ((b & 0x80) == 0) {
            r |= static_cast<std::uint32_t>(b) << bounded;
            out = r;
            return true;
        }
        r |= static_cast<std::uint32_t>(b & 0x7F) << bounded;
    }
    out = r;
    return true;
}

bool ReadMcPage(std::span<const std::uint8_t> d, std::size_t& pos, std::int64_t& out) {
    std::uint64_t r = 0;
    bool negative = false;
    for (int shift = 0; shift < 35; shift += 7) {
        if (pos >= d.size()) return false;
        std::uint8_t b = d[pos++];
        if ((b & 0x80) == 0) {
            if ((b & 0x40) != 0) {
                negative = true;
                b = static_cast<std::uint8_t>(b & 0xBF);
            }
            r |= static_cast<std::uint64_t>(b) << shift;
            out = negative ? -static_cast<std::int64_t>(r) : static_cast<std::int64_t>(r);
            return true;
        }
        r |= static_cast<std::uint64_t>(b & 0x7F) << shift;
    }
    out = static_cast<std::int64_t>(r);
    return true;
}

void AppendUmc(std::vector<std::uint8_t>& out, std::uint64_t v) {
    while (v >= 0x80) {
        out.push_back(static_cast<std::uint8_t>((v & 0x7F) | 0x80));
        v >>= 7;
    }
    out.push_back(static_cast<std::uint8_t>(v));
}

void AppendMc(std::vector<std::uint8_t>& out, std::int64_t v) {
    const bool neg = v < 0;
    std::uint64_t u = neg ? static_cast<std::uint64_t>(-v) : static_cast<std::uint64_t>(v);

    std::uint8_t groups[10];
    int n = 0;
    while (u >= 0x40) {
        groups[n++] = static_cast<std::uint8_t>((u & 0x7F) | 0x80);
        u >>= 7;
    }
    groups[n++] = static_cast<std::uint8_t>(neg ? (u | 0x40) : u);
    for (int i = 0; i < n; ++i) out.push_back(groups[i]);
}

std::optional<R2004PlusSectionEdits> EditObjectStreamVarLenImpl(
    std::span<const std::uint8_t> objects_content,
    std::span<const std::uint8_t> handles_content, DwgVersion version,
    const GeometryEditMap& edits, Diagnostics& diags,
    const dwg::core::format::ClassTable* classes,
    const std::map<std::uint64_t, MLeaderObjectContextDataCapture>* mleader_context_edits) {
    std::vector<std::uint32_t> starts;
    const auto map_raw = ParseHandleOffsets(handles_content, diags);
    std::set<std::uint32_t> seen;
    for (const auto& m : map_raw) {
        if (m.offset != 0 && static_cast<std::uint64_t>(m.offset) + 2 < objects_content.size()) {
            starts.push_back(m.offset);
            seen.insert(m.offset);
        }
    }
    const auto rescan = RescanUnmappedObjects(objects_content, version, seen, diags);
    for (const auto& f : rescan.frames) starts.push_back(f.MsStart());
    std::sort(starts.begin(), starts.end(), std::greater<std::uint32_t>{});
    starts.erase(std::unique(starts.begin(), starts.end()), starts.end());

    std::vector<std::uint8_t> buf(objects_content.begin(), objects_content.end());
    const bool r2010_plus = IsR2010Plus(version);
    struct Shift {
        std::uint32_t start;
        std::int64_t delta;
    };
    std::vector<Shift> shifts;
    R2004PlusSectionEdits out;
    for (const std::uint32_t s : starts) {
        if (static_cast<std::size_t>(s) + 2 > buf.size()) continue;

        if (mleader_context_edits != nullptr && !mleader_context_edits->empty()) {
            std::int64_t type_end = -1;
            std::size_t frame_end = 0;
            std::int16_t code = ParseFrameEnvelope(buf, s, r2010_plus, &type_end, &frame_end);
            std::int16_t canon = code;
            if (canon >= 500 && classes != nullptr) canon = classes->Normalize(canon);
            if (canon == 567 && type_end >= 0) {
                io::BitReader hbr(buf, static_cast<std::size_t>(type_end) >> 3);
                hbr.SeekBits(type_end);
                const auto own = hbr.ReadHandle();
                auto it = mleader_context_edits->find(own.value);
                if (it != mleader_context_edits->end()) {
                    const auto carried =
                        CarryMLeaderObjectContextFrame(buf, s, it->second, version);
                    if (!carried.carried) {
                        diags.Warn("对象流编辑: 567 h=0x" + Hex64(own.value) +
                                   " 按源位锚重发失败: " + carried.why);
                        return std::nullopt;
                    }
                    const std::size_t old_len = frame_end - s;
                    std::vector<std::uint8_t> next;
                    next.reserve(buf.size() + carried.frame.size() - old_len);
                    next.insert(next.end(), buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(s));
                    next.insert(next.end(), carried.frame.begin(), carried.frame.end());
                    next.insert(next.end(), buf.begin() + static_cast<std::ptrdiff_t>(s + old_len),
                                buf.end());
                    buf = std::move(next);
                    ++out.edited_frames;
                    out.edited_handles.push_back(own.value);
                    continue;
                }
                continue;
            }
        }
        EntityCommonSection sec;
        std::string why;
        if (!TryParseEntityCommonSection(buf, s, version, &sec, &why)) continue;
        if (edits.find(sec.own.value) == edits.end()) continue;
        auto re = ReencodeEntityFrame(buf, s, version, diags, &edits, classes,
                                      true);
        if (!re) {
            diags.Warn("对象流编辑: 句柄 0x" + Hex64(sec.own.value) +
                       " 的编辑未能应用（帧重编码失败）");
            return std::nullopt;
        }
        if (!re->edited) continue;

        const std::uint64_t old_len = static_cast<std::uint64_t>(sec.ms_consumed) +
                                      sec.r2010_umc_len + sec.ms_size + 2;
        if (static_cast<std::uint64_t>(s) + old_len > buf.size()) {
            diags.Warn("对象流编辑: 源帧越出对象节");
            return std::nullopt;
        }
        if (re->resized) {

            std::vector<std::uint8_t> next;
            next.reserve(buf.size() + re->bytes.size() - old_len);
            next.insert(next.end(), buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(s));
            next.insert(next.end(), re->bytes.begin(), re->bytes.end());
            next.insert(next.end(), buf.begin() + static_cast<std::ptrdiff_t>(s + old_len),
                        buf.end());
            buf = std::move(next);
            shifts.push_back({s, static_cast<std::int64_t>(re->bytes.size()) -
                                      static_cast<std::int64_t>(old_len)});
        } else {
            std::copy(re->bytes.begin(), re->bytes.end(), buf.begin() + s);
        }
        ++out.edited_frames;
        out.edited_handles.push_back(re->handle);
    }

    auto map_offset = [&](std::uint64_t old_off) -> std::uint64_t {
        std::int64_t shifted = static_cast<std::int64_t>(old_off);
        for (const auto& sh : shifts) {
            if (sh.start < old_off) shifted += sh.delta;
        }
        return static_cast<std::uint64_t>(shifted);
    };
    auto handles_out = detail::RewriteHandlesPages(handles_content, map_offset);
    if (!handles_out) {
        diags.Warn("对象流编辑: HANDLES 页重排失败");
        return std::nullopt;
    }
    out.var_len = !shifts.empty();
    out.objects_content = std::move(buf);
    out.handles_content = std::move(*handles_out);
    return out;
}

}

std::optional<std::vector<std::uint8_t>> detail::RewriteHandlesPages(
    std::span<const std::uint8_t> section,
    const std::function<std::uint64_t(std::uint64_t)>& map_offset) {
    std::vector<std::uint8_t> out;
    std::size_t pos = 0;
    int guard = 0;
    while (pos + 2 <= section.size() && guard++ < 100000) {
        const std::size_t page_size =
            (static_cast<std::size_t>(section[pos]) << 8) | section[pos + 1];
        if (page_size == 0 || page_size > 2040 || pos + 2 + page_size > section.size()) break;
        std::size_t p = pos + 2;
        const std::size_t page_end = pos + page_size;
        std::vector<std::uint8_t> records;
        std::uint64_t last_handle = 0;
        std::int64_t last_offset = 0;
        std::int64_t last_new_offset = 0;
        while (p < page_end) {
            std::uint64_t handle_delta = 0;
            std::int64_t offset_delta = 0;
            if (!ReadUmcPage(section, p, handle_delta)) break;
            if (handle_delta == 0) break;
            if (!ReadMcPage(section, p, offset_delta)) break;
            last_handle += handle_delta;
            last_offset += offset_delta;
            const std::uint64_t new_off = map_offset(last_offset);
            AppendUmc(records, handle_delta);
            AppendMc(records, static_cast<std::int64_t>(new_off) - last_new_offset);
            last_new_offset = static_cast<std::int64_t>(new_off);
        }
        const std::size_t new_page_size = records.size() + 2;

        if (new_page_size > 2040) return std::nullopt;
        out.push_back(static_cast<std::uint8_t>((new_page_size >> 8) & 0xFF));
        out.push_back(static_cast<std::uint8_t>(new_page_size & 0xFF));
        out.insert(out.end(), records.begin(), records.end());
        const std::uint16_t crc = ComputeCrc16Dwg(std::span<const std::uint8_t>(
            out.data() + (out.size() - records.size() - 2), records.size() + 2));
        out.push_back(static_cast<std::uint8_t>((crc >> 8) & 0xFF));
        out.push_back(static_cast<std::uint8_t>(crc & 0xFF));
        pos = page_end + 2;
    }
    out.insert(out.end(), section.begin() + static_cast<std::ptrdiff_t>(pos), section.end());
    return out;
}

std::optional<ObjectStreamEditResult> EditObjectStream(
    std::span<const std::uint8_t> objects_content,
    std::span<const std::uint8_t> handles_content, DwgVersion version,
    const GeometryEditMap& edits, Diagnostics& diags,
    const dwg::core::format::ClassTable* classes) {
    if (objects_content.empty() || edits.empty()) return std::nullopt;

    std::vector<std::uint32_t> starts;
    const auto map_raw = ParseHandleOffsets(handles_content, diags);
    std::set<std::uint32_t> seen;
    for (const auto& m : map_raw) {
        if (m.offset != 0 && static_cast<std::uint64_t>(m.offset) + 2 < objects_content.size()) {
            starts.push_back(m.offset);
            seen.insert(m.offset);
        }
    }
    const auto rescan = RescanUnmappedObjects(objects_content, version, seen, diags);
    for (const auto& f : rescan.frames) starts.push_back(f.MsStart());

    ObjectStreamEditResult result;
    if (!ApplyEditsToBuffer(objects_content, std::move(starts), version, edits, diags,
                            &result, classes)) {
        return std::nullopt;
    }
    return result;
}

std::optional<ObjectStreamEditResult> EditR2000ObjectStream(std::span<const std::uint8_t> file,
                                                            const GeometryEditMap& edits,
                                                            Diagnostics& diags,
                                                            const dwg::core::format::ClassTable*
                                                                classes) {
    if (file.empty() || edits.empty()) return std::nullopt;
    auto container = format::ContainerR2000::TryParse(file, diags);
    if (!container) return std::nullopt;

    std::vector<std::uint32_t> starts;
    for (const auto& [handle, offset] : container->ObjectMap()) {
        if (offset != 0 && static_cast<std::uint64_t>(offset) + 2 < file.size()) {
            starts.push_back(offset);
        }
    }

    ObjectStreamEditResult result;
    if (!ApplyEditsToBuffer(file, std::move(starts), DwgVersion::kAc1015, edits, diags,
                            &result, classes)) {
        return std::nullopt;
    }
    return result;
}

std::optional<ObjectStreamEditResult> EditR2000ObjectStreamResizing(
    std::span<const std::uint8_t> file, const GeometryEditMap& edits, Diagnostics& diags,
    const dwg::core::format::ClassTable* classes,
    const std::map<std::uint64_t, std::vector<std::uint8_t>>* frame_patches) {
    const bool has_patches = frame_patches != nullptr && !frame_patches->empty();
    if (file.empty() || (edits.empty() && !has_patches)) return std::nullopt;
    auto container = format::ContainerR2000::TryParse(file, diags);
    if (!container) return std::nullopt;

    std::vector<std::pair<std::uint32_t, std::uint64_t>> ordered;
    for (const auto& [handle, offset] : container->ObjectMap()) {
        if (offset != 0 && static_cast<std::uint64_t>(offset) + 2 < file.size()) {
            ordered.emplace_back(offset, handle);
        }
    }
    std::sort(ordered.begin(), ordered.end());
    ordered.erase(std::unique(ordered.begin(), ordered.end()),
                  ordered.end());

    ObjectStreamEditResult result;
    result.total_frames = static_cast<int>(ordered.size());
    std::vector<format::R2000FrameReplacement> replacements;
    bool any_resized = false;
    for (const auto& [offset, handle] : ordered) {

        if (has_patches) {
            const auto pit = frame_patches->find(handle);
            if (pit != frame_patches->end()) {
                ++result.edited_frames;
                result.edited_handles.push_back(handle);
                any_resized = true;
                format::R2000FrameReplacement rep;
                rep.old_offset = offset;
                rep.bytes = pit->second;
                replacements.push_back(std::move(rep));
                continue;
            }
        }
        if (edits.find(handle) == edits.end()) continue;
        auto re = ReencodeEntityFrame(file, offset, DwgVersion::kAc1015, diags, &edits,
                                      classes, true);
        if (!re) {

            diags.Warn("对象流编辑: 句柄 0x" + Hex64(handle) + " 的编辑未能应用（帧重编码失败）");
            return std::nullopt;
        }

        if (re->edited) {
            ++result.edited_frames;
            result.edited_handles.push_back(re->handle);
        }
        any_resized = any_resized || re->resized;
        format::R2000FrameReplacement rep;
        rep.old_offset = offset;
        rep.bytes = std::move(re->bytes);
        replacements.push_back(std::move(rep));
    }

    if (!any_resized && !has_patches) {

        return EditR2000ObjectStream(file, edits, diags, classes);
    }

    auto rebuilt = format::RebuildR2000FileWithFrameReplacements(file, replacements, diags);
    if (!rebuilt) return std::nullopt;
    result.content = std::move(*rebuilt);
    return result;
}

std::optional<R2004PlusSectionEdits> EditR2004PlusSections(
    std::span<const std::uint8_t> source, DwgVersion version,
    const GeometryEditMap& edits, Diagnostics& diags,
    const dwg::core::format::ClassTable* classes,
    const std::map<std::uint64_t, MLeaderObjectContextDataCapture>* mleader_context_edits) {
    const bool has_mleader_edits =
        mleader_context_edits != nullptr && !mleader_context_edits->empty();
    if (source.empty() || (edits.empty() && !has_mleader_edits)) return std::nullopt;

    if (version != DwgVersion::kAc1021 && !IsR2004Plus(version)) {
        return std::nullopt;
    }

    std::vector<std::uint8_t> objects;
    std::vector<std::uint8_t> handles;
    if (version == DwgVersion::kAc1021) {
        auto c = format::ContainerR2007::TryParse(source, diags);
        if (!c) return std::nullopt;
        auto o = c->ReadSection(source, "AcDb:AcDbObjects", diags);
        auto h = c->ReadSection(source, "AcDb:Handles", diags);
        if (!o || !h) {
            diags.Warn("变长编辑: AcDb:AcDbObjects / AcDb:Handles 节取不出");
            return std::nullopt;
        }
        objects = std::move(o->MutableData());
        handles = std::move(h->MutableData());
    } else {
        auto c = format::ContainerR2004::TryParse(source, version, diags);
        if (!c) return std::nullopt;
        const format::Section* o = c->FindSection("AcDb:AcDbObjects");
        const format::Section* h = c->FindSection("AcDb:Handles");
        if (o == nullptr || h == nullptr) {
            diags.Warn("变长编辑: AcDb:AcDbObjects / AcDb:Handles 节取不出");
            return std::nullopt;
        }
        objects = o->Data();
        handles = h->Data();
    }

    if (!has_mleader_edits) {
        auto same = EditObjectStream(objects, handles, version, edits, diags, classes);
        if (same) {
            R2004PlusSectionEdits r;
            r.var_len = false;
            r.objects_content = std::move(same->content);
            r.handles_content = handles;
            r.edited_frames = same->edited_frames;
            r.edited_handles = std::move(same->edited_handles);
            return r;
        }
    }

    auto vl = EditObjectStreamVarLenImpl(objects, handles, version, edits, diags, classes,
                                         mleader_context_edits);
    if (!vl) return std::nullopt;
    vl->var_len = true;
    return vl;
}

}
