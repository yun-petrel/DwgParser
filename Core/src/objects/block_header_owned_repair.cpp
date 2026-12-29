#include "dwg/core/objects/block_header_owned_repair.hpp"

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/format/class_table.hpp"
#include "dwg/core/format/container_r2004.hpp"
#include "dwg/core/format/r2004_writer.hpp"
#include "dwg/core/format/section_transform.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/handle_map.hpp"
#include "dwg/core/objects/object_head_writer.hpp"
#include "dwg/core/objects/object_rescan.hpp"
#include "dwg/core/objects/object_stream_frame_patch.hpp"

#include "named_object_reencoder_internal.hpp"

namespace dwg::core::objects {
namespace {

using named_object_detail::AssembleFrame;
using named_object_detail::BeginBody;
using named_object_detail::FrameEnvelope;
using named_object_detail::TryLocateStringAreaStart;
using named_object_detail::TryReadEnvelope;

constexpr std::int16_t kTypeBlockHeader = 0x31;
constexpr std::int32_t kMaxOwned = 4096;

std::string Hex(std::uint64_t v) {
    std::string s;
    do {
        s.insert(s.begin(), "0123456789ABCDEF"[v & 0xF]);
        v >>= 4;
    } while (v != 0);
    return s;
}

struct RefSpan {
    io::HandleReference ref;
    std::int64_t start = 0;
    std::int64_t end = 0;
};

struct BlockScan {
    ObjectHead head;
    std::int64_t num_start = 0;
    std::int64_t num_end = 0;
    std::int32_t num_owned = 0;
    std::int64_t hs = 0;
    std::int64_t vec_start = 0;
    std::int64_t vec_end = 0;
    std::vector<RefSpan> owned;
};

bool WalkBlockScalars(std::span<const std::uint8_t> data, const FrameEnvelope& env,
                      DwgVersion version, BlockScan* out, std::string* why) {
    try {
        io::BitReader br(data);
        br.SeekBits(out->head.body_start_bit);
        (void)br.ReadBS();
        for (int i = 0; i < 5; ++i) (void)br.ReadB();
        out->num_start = br.BitPosition();
        out->num_owned = br.ReadBL();
        out->num_end = br.BitPosition();
        if (out->num_owned < 0 || out->num_owned > kMaxOwned) {
            *why = "num_owned 越界=" + std::to_string(out->num_owned);
            return false;
        }
        (void)br.ReadBD();
        (void)br.ReadBD();
        (void)br.ReadBD();

        std::int64_t guard = 0;
        while (true) {
            if (br.BitPosition() + 8 > env.hs) {
                *why = "inserts 循环越出数据区";
                return false;
            }
            if (br.ReadRC() == 0) break;
            if (++guard > 0xF000) {
                *why = "inserts 计数越界";
                return false;
            }
        }
        const std::int32_t preview = br.ReadBL();
        if (preview < 0 || preview > 0xA00000) {
            *why = "preview 尺寸越界=" + std::to_string(preview);
            return false;
        }
        if (br.BitPosition() + static_cast<std::int64_t>(preview) * 8 > env.hs) {
            *why = "preview 越出数据区";
            return false;
        }
        br.SeekBits(br.BitPosition() + static_cast<std::int64_t>(preview) * 8);
        (void)br.ReadBS();
        (void)br.ReadB();
        (void)br.ReadRC();
        const std::int64_t scalar_end = br.BitPosition();
        std::int64_t str_start = env.hs;
        std::string area_why;
        if (!TryLocateStringAreaStart(data, env.hs, env.body_bit, &str_start, &area_why)) {
            *why = "串区定位失败（" + area_why + "）";
            return false;
        }
        if (str_start == env.hs) {
            *why = "无集中串区（has_strings=0）—— 本刀只处理带串区帧";
            return false;
        }
        if (scalar_end != str_start) {
            *why = "标量闭合失配（标量停点 " + std::to_string(scalar_end) + " / 串区起点 " +
                   std::to_string(str_start) + "）";
            return false;
        }
        why->clear();
        return true;
    } catch (const io::BitStreamError& ex) {
        *why = std::string("标量面解不动（") + ex.what() + "）";
        return false;
    }
}

bool WalkBlockOwned(std::span<const std::uint8_t> data, const FrameEnvelope& env,
                    DwgVersion version, BlockScan* out, std::string* why) {
    try {
        const std::int64_t crc_bit = (env.frame_end - 2) * 8;
        io::BitReader hb(data);
        hb.SeekBits(env.hs);
        (void)hb.ReadHandle();
        for (std::int32_t i = 0; i < out->head.num_reactors; ++i) (void)hb.ReadHandle();
        if (!IsR2004Plus(version) || !out->head.is_xdic_missing) (void)hb.ReadHandle();
        int prev_code = -1;
        bool found = false;
        while (hb.BitPosition() + 8 <= crc_bit) {
            RefSpan span;
            span.start = hb.BitPosition();
            span.ref = hb.ReadHandle();
            span.end = hb.BitPosition();
            if (span.ref.code == 0 && span.ref.value == 0) break;
            if (span.ref.code == 3 && prev_code == 5) {
                found = true;
                out->vec_start = span.end;
                break;
            }
            prev_code = span.ref.code;
        }
        if (!found) {
            *why = "句柄流里找不到 owned 向量锚（block_entity）";
            return false;
        }
        out->owned.clear();
        out->owned.reserve(static_cast<std::size_t>(out->num_owned));
        for (std::int32_t i = 0; i < out->num_owned; ++i) {
            if (hb.BitPosition() + 8 > crc_bit) {
                *why = "owned 向量越出帧";
                return false;
            }
            RefSpan span;
            span.start = hb.BitPosition();
            span.ref = hb.ReadHandle();
            span.end = hb.BitPosition();
            if (span.ref.code != 3) {
                *why = "owned 向量第 " + std::to_string(i) + " 枚不是 (3,·)（code=" +
                       std::to_string(span.ref.code) + "）";
                return false;
            }
            out->owned.push_back(span);
        }
        out->vec_end = hb.BitPosition();
        if (out->vec_end > crc_bit) {
            *why = "owned 向量越过 CRC";
            return false;
        }
        why->clear();
        return true;
    } catch (const io::BitStreamError& ex) {
        *why = std::string("句柄流解不动（") + ex.what() + "）";
        return false;
    }
}

bool ScanBlockFrame(std::span<const std::uint8_t> data, std::uint32_t start, DwgVersion version,
                    const format::ClassTable* classes, FrameEnvelope* env, BlockScan* out,
                    std::string* why) {
    if (!TryReadEnvelope(data, start, version, classes, env, why)) return false;
    if (env->canonical_type_code != kTypeBlockHeader) {
        *why = "非 BLOCK_HEADER";
        return false;
    }
    if (!TryParseObjectHead(data, env->body_bit, version, &out->head, why)) return false;
    out->hs = env->hs;
    if (!WalkBlockScalars(data, *env, version, out, why)) return false;
    return WalkBlockOwned(data, *env, version, out, why);
}

std::vector<std::uint32_t> CollectFrameStarts(std::span<const std::uint8_t> objects,
                                              std::span<const std::uint8_t> handles,
                                              DwgVersion version,
                                              std::set<std::uint32_t>* out_mapped,
                                              Diagnostics& diags) {
    std::vector<std::uint32_t> starts;
    for (const auto& m : ParseHandleOffsets(handles, diags)) {
        if (m.offset == 0 || static_cast<std::uint64_t>(m.offset) + 2 >= objects.size()) continue;
        starts.push_back(m.offset);
        out_mapped->insert(m.offset);
    }
    const auto rescan = RescanUnmappedObjects(objects, version, *out_mapped, diags);
    for (const auto& f : rescan.frames) starts.push_back(f.MsStart());
    std::sort(starts.begin(), starts.end());
    starts.erase(std::unique(starts.begin(), starts.end()), starts.end());
    return starts;
}

std::vector<std::uint8_t> RebuildOwnedFrame(std::span<const std::uint8_t> data,
                                            const FrameEnvelope& env, DwgVersion version,
                                            const BlockScan& scan, const std::vector<bool>& keep,
                                            std::int32_t new_num) {
    io::BitWriter body;
    BeginBody(body, env.raw_type_code, version);
    body.CopyBitsFrom(data, env.body_bit, scan.num_start - env.body_bit);
    body.WriteBL(static_cast<std::uint32_t>(new_num));
    body.CopyBitsFrom(data, scan.num_end, env.hs - scan.num_end);
    const std::int64_t hs_local = body.BitPosition();
    body.CopyBitsFrom(data, env.hs, scan.vec_start - env.hs);
    for (std::size_t i = 0; i < keep.size(); ++i) {
        if (!keep[i]) continue;
        body.CopyBitsFrom(data, scan.owned[i].start, scan.owned[i].end - scan.owned[i].start);
    }
    const std::int64_t crc_bit = (env.frame_end - 2) * 8;
    body.CopyBitsFrom(data, scan.vec_end, crc_bit - scan.vec_end);
    return AssembleFrame(body, hs_local, version);
}

bool VerifySections(std::span<const std::uint8_t> product, DwgVersion version,
                    std::span<const std::uint8_t> objects_content,
                    std::span<const std::uint8_t> handles_content, Diagnostics& diags) {
    Diagnostics local;
    auto container = format::ContainerR2004::TryParse(product, version, local);
    if (!container) {
        diags.Warn("修复自证: 产物容器解不出");
        return false;
    }
    const format::Section* o = container->FindSection("AcDb:AcDbObjects");
    const format::Section* h = container->FindSection("AcDb:Handles");
    if (o == nullptr || h == nullptr) {
        diags.Warn("修复自证: 产物缺对象节/句柄节");
        return false;
    }
    if (o->Data() != std::vector<std::uint8_t>(objects_content.begin(), objects_content.end())) {
        diags.Warn("修复自证: 产物对象节解压内容与补丁面不符");
        return false;
    }
    if (h->Data() != std::vector<std::uint8_t>(handles_content.begin(), handles_content.end())) {
        diags.Warn("修复自证: 产物句柄节解压内容与补丁面不符");
        return false;
    }
    return true;
}

}

std::optional<BlockOwnedRepairResult> RepairBlockOwnedDuplicates(
    std::span<const std::uint8_t> source, Diagnostics& diags) {
    if (source.size() < 6) {
        diags.Warn("BLOCK_HEADER owned 修复: 源图过小");
        return std::nullopt;
    }
    const DwgVersion version = ParseVersionSignature(
        std::string_view(reinterpret_cast<const char*>(source.data()), 6));

    if (version != DwgVersion::kAc1024 && version != DwgVersion::kAc1027 &&
        version != DwgVersion::kAc1032) {
        diags.Warn("BLOCK_HEADER owned 修复: 仅支持 AC1024/AC1027/AC1032 同档，本档是 " +
                   std::string(VersionSignature(version)));
        return std::nullopt;
    }
    auto container = format::ContainerR2004::TryParse(source, version, diags);
    if (!container) {
        diags.Warn("BLOCK_HEADER owned 修复: 源容器解不出（R2004 家族）");
        return std::nullopt;
    }
    const format::Section* objects = container->FindSection("AcDb:AcDbObjects");
    const format::Section* handles = container->FindSection("AcDb:Handles");
    if (objects == nullptr || handles == nullptr) {
        diags.Warn("BLOCK_HEADER owned 修复: 源图缺对象节/句柄节");
        return std::nullopt;
    }
    std::optional<format::ClassTable> classes;
    if (const format::Section* cls = container->FindSection("AcDb:Classes"); cls != nullptr)
        classes = format::ClassTable::Parse(cls->Data(), version);
    const format::ClassTable* cls = classes.has_value() ? &*classes : nullptr;

    std::set<std::uint32_t> mapped_offsets;
    const auto starts =
        CollectFrameStarts(objects->Data(), handles->Data(), version, &mapped_offsets, diags);
    BlockOwnedRepairResult result;
    std::map<std::uint64_t, std::vector<std::uint8_t>> patches;

    std::map<std::uint64_t, std::uint32_t> chosen;
    std::vector<std::uint64_t> order;
    for (const std::uint32_t start : starts) {
        FrameEnvelope probe_env;
        std::string probe_why;
        if (!TryReadEnvelope(objects->Data(), start, version, cls, &probe_env, &probe_why))
            continue;
        if (probe_env.canonical_type_code != kTypeBlockHeader) continue;
        ObjectHead probe_head;
        std::string head_why;
        if (!TryParseObjectHead(objects->Data(), probe_env.body_bit, version, &probe_head,
                                &head_why))
            continue;
        const std::uint64_t h = probe_head.own.value;
        if (h == 0) continue;
        const bool is_mapped = mapped_offsets.count(start) != 0;
        const auto it = chosen.find(h);
        if (it == chosen.end()) {
            chosen.emplace(h, start);
            order.push_back(h);
        } else if (is_mapped && mapped_offsets.count(it->second) == 0) {
            it->second = start;
        }
    }

    for (const std::uint64_t picked : order) {
        const std::uint32_t start = chosen.at(picked);
        FrameEnvelope env;
        std::string why;
        if (!TryReadEnvelope(objects->Data(), start, version, cls, &env, &why)) continue;
        BlockScan scan;
        if (!ScanBlockFrame(objects->Data(), start, version, cls, &env, &scan, &why)) {

            if (why.find("无集中串区") != std::string::npos) {
                diags.Info("BLOCK_HEADER owned 修复: 帧 0x" + Hex(start) +
                           " 无集中串区，跳过（不动）");
                continue;
            }
            diags.Warn("BLOCK_HEADER owned 修复: 帧 0x" + Hex(start) + " 帧形不合（" + why +
                       "）");
            return std::nullopt;
        }
        BlockOwnedRepairRecord rec;
        rec.handle = scan.head.own.value != 0 ? scan.head.own.value : 0;
        if (rec.handle == 0 || rec.handle != picked) {
            diags.Warn("BLOCK_HEADER owned 修复: 帧 0x" + Hex(start) + " 身份漂移（own=0x" +
                       Hex(rec.handle) + " / 预期 0x" + Hex(picked) + "）");
            return std::nullopt;
        }
        rec.num_owned_before = scan.num_owned;
        rec.num_owned_after = scan.num_owned;
        rec.bytes_before = static_cast<std::size_t>(env.frame_end) - env.ms_start;
        rec.bytes_after = rec.bytes_before;

        std::vector<bool> keep(scan.owned.size(), true);
        std::map<std::uint64_t, std::uint32_t> first_seen;
        std::vector<OwnedRemovedRef> removed;
        for (std::size_t i = 0; i < scan.owned.size(); ++i) {
            const std::uint64_t v = scan.owned[i].ref.value;
            const auto it = first_seen.find(v);
            if (it == first_seen.end()) {
                first_seen.emplace(v, static_cast<std::uint32_t>(i));
                continue;
            }
            keep[i] = false;
            OwnedRemovedRef r;
            r.index = static_cast<std::uint32_t>(i);
            r.first_index = it->second;
            r.handle = v;
            removed.push_back(r);
        }
        if (!removed.empty()) {
            const std::int32_t new_num =
                scan.num_owned - static_cast<std::int32_t>(removed.size());
            auto frame = RebuildOwnedFrame(objects->Data(), env, version, scan, keep, new_num);
            if (frame.empty()) {
                diags.Warn("BLOCK_HEADER owned 修复: 帧 h=0x" + Hex(rec.handle) + " 重建失败");
                return std::nullopt;
            }

            FrameEnvelope check_env;
            BlockScan check;
            std::string check_why;
            if (!ScanBlockFrame(frame, 0, version, cls, &check_env, &check, &check_why)) {
                diags.Warn("BLOCK_HEADER owned 修复: 重建帧自证失败（" + check_why + "）");
                return std::nullopt;
            }
            if (check.num_owned != new_num) {
                diags.Warn("BLOCK_HEADER owned 修复: 重建帧 num_owned 不符（期望 " +
                           std::to_string(new_num) + " / 实得 " +
                           std::to_string(check.num_owned) + "）");
                return std::nullopt;
            }
            rec.num_owned_after = new_num;
            rec.bytes_after = frame.size();
            rec.removed = std::move(removed);
            result.duplicates_removed += static_cast<int>(rec.removed.size());
            patches.emplace(rec.handle, std::move(frame));
        }
        result.frames.push_back(std::move(rec));
        ++result.frames_scanned;
    }

    if (patches.empty()) {

        result.changed = false;
        result.bytes.assign(source.begin(), source.end());
        return result;
    }

    auto patched = PatchObjectStreamFrames(objects->Data(), handles->Data(), version, patches,
                                           diags, cls);
    if (!patched) {
        diags.Warn("BLOCK_HEADER owned 修复: 整帧补丁失败（对象节/HANDLES 重排被拒）");
        return std::nullopt;
    }
    const std::vector<std::uint8_t>& new_objects = patched->objects_content;
    const std::vector<std::uint8_t>& new_handles = patched->handles_content;
    const format::SectionTransform transform =
        [&](const format::SectionEditInput& in) -> std::optional<std::vector<std::uint8_t>> {
        if (in.name == "AcDb:AcDbObjects") return new_objects;
        if (in.name == "AcDb:Handles") return new_handles;
        return std::nullopt;
    };
    auto built = format::R2004Writer::TryBuild(source, diags, transform);
    if (!built) {
        diags.Warn("BLOCK_HEADER owned 修复: 容器重写失败（R2004Writer::TryBuild 拒绝）");
        return std::nullopt;
    }
    if (!VerifySections(*built, version, new_objects, new_handles, diags)) {
        diags.Warn("BLOCK_HEADER owned 修复: 产物自证不过（解压内容与补丁面不符）");
        return std::nullopt;
    }
    result.changed = true;
    result.bytes = std::move(*built);
    return result;
}

}
