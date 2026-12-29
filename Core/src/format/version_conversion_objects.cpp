#include "version_conversion_internal.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <iostream>
#include <string>
#include <vector>

#include "dwg/core/format/class_table.hpp"
#include "dwg/core/format/frame_head_family_bridge.hpp"
#include "dwg/core/format/frame_head_family_bridge_up.hpp"
#include "dwg/core/format/acds_data_tree.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/model/entities/symbol_tables.hpp"
#include "dwg/core/objects/entity_frame_reencoder.hpp"
#include "dwg/core/objects/handle_stream_transcode.hpp"
#include "dwg/core/objects/minimal_proxy_frame.hpp"
#include "dwg/core/objects/modeler_geometry_codec.hpp"
#include "dwg/core/objects/named_object_reencoder.hpp"
#include "dwg/core/objects/object_head_eed_down.hpp"
#include "dwg/core/objects/object_head_eed_up.hpp"
#include "dwg/core/objects/object_head_writer.hpp"
#include "dwg/core/objects/object_frame_rekey.hpp"
#include "dwg/core/objects/object_rescan.hpp"
#include "dwg/core/objects/object_walker.hpp"
#include "dwg/core/objects/reader/entity_reader.hpp"
#include "../objects/entity_frame_reencoder_ops.hpp"
#include "../objects/reader/entity_type_codes.hpp"
#include "../objects/named_object_reencoder_internal.hpp"

namespace dwg::core::version_conversion_detail {

bool ReencodeObjectStream(Canonical& doc, DwgVersion target,
                          const std::map<std::int16_t, std::int16_t>& class_rekey,
                          const format::ClassTable& classes, ConvertStats& stats,
                          Diagnostics& diags, const R2000VxPlan* vx_plan) {

    objects::eed_up::ResetFallback();
    objects::eed_down::ResetFallback();
    if (doc.handle_pairs.empty() || doc.objects.empty()) {
        diags.Warn("跨版本转换：对象流为空，无帧可重编码");
        return true;
    }

    int class_rekeyed = 0;
    auto apply_class_rekey = [&](std::vector<std::uint8_t>& bytes, DwgVersion frame_version) {
        if (class_rekey.empty() || bytes.size() < 4) return;
        const std::int16_t current = ReadFrameTypeCode(bytes, frame_version);
        const auto it = class_rekey.find(current);
        if (it == class_rekey.end() || it->second == current) return;
        std::string why;
        std::vector<std::uint8_t> rekeyed;
        if (objects::TryReemitFrameType(bytes, frame_version, it->second, &rekeyed, &why)) {
            bytes = std::move(rekeyed);
            ++class_rekeyed;
        } else {
            diags.Warn("跨版本转换：类号重键被拒（类型码 " + std::to_string(current) +
                       " → " + std::to_string(it->second) + "：" + why + "）——该帧按原码搬");
        }
    };

    struct FrameRef {
        std::uint64_t handle = 0;
        std::uint32_t offset = 0;

        bool mapped = true;
    };

    std::set<std::uint64_t> drop_handles = LoadDropHandlesFromEnv();
    R2013PruneCounts prune_counts;
    const std::size_t drop_before_prune = drop_handles.size();
    AddR2013PruneToDropSet(doc, target, &drop_handles, diags, &prune_counts);

    std::vector<std::pair<std::size_t, std::size_t>> skip_ranges;
    for (const auto& [h, off] : doc.handle_pairs) {
        if (drop_handles.count(h) == 0 || off == 0 || off >= doc.objects.size()) continue;
        skip_ranges.emplace_back(
            off, ComputeSourceFrameEnd(doc.objects, doc.source, off));
    }
    std::vector<FrameRef> order;
    order.reserve(doc.handle_pairs.size());
    for (const auto& [h, off] : doc.handle_pairs) {
        if (drop_handles.count(h) != 0) continue;
        order.push_back({h, off, true});
    }

    {
        std::set<std::uint32_t> seen_offsets;
        for (const auto& [h, off] : doc.handle_pairs) {
            if (off != 0) seen_offsets.insert(off);
        }

        if (!seen_offsets.empty()) {
            const auto extra = objects::RescanUnmappedObjects(doc.objects, doc.source,
                                                             seen_offsets, diags);
            for (const auto& fx : extra.frames) {
                order.push_back({0, fx.MsStart(), false});
            }
        }
    }
    std::sort(order.begin(), order.end(),
              [](const FrameRef& a, const FrameRef& b) { return a.offset < b.offset; });

    const auto class_name_is = [&classes](std::int16_t code, const std::string& want) {
        if (code < 500 || classes.Empty()) return false;
        const std::string name(classes.NameOf(code));
        if (name.size() != want.size()) return false;
        for (std::size_t i = 0; i < name.size(); ++i) {
            const char a = name[i] >= 'a' && name[i] <= 'z'
                               ? static_cast<char>(name[i] - 'a' + 'A')
                               : name[i];
            if (a != want[i]) return false;
        }
        return true;
    };

    const char* proxy_env = std::getenv("DWG_T1077_PROXY");

    const bool proxy_experiment =
        (proxy_env == nullptr || std::string(proxy_env) != "0") &&
        static_cast<std::uint16_t>(doc.source) <
            static_cast<std::uint16_t>(DwgVersion::kAc1027);
    const bool carry_experiment = std::getenv("DWG_T1077_CARRY_CUSTOM") != nullptr;

    std::vector<PrecheckFrameRef> precheck_refs;
    precheck_refs.reserve(order.size());
    for (const auto& r : order) precheck_refs.push_back({r.handle, r.offset});
    if (!PrecheckCustomObjectsForR2013Target(doc.objects, doc.source, target, precheck_refs,
                                             classes, proxy_experiment, carry_experiment,
                                             diags)) {
        return false;
    }

    const bool inline_acis =
        static_cast<std::uint16_t>(doc.source) >= static_cast<std::uint16_t>(DwgVersion::kAc1027) &&
        static_cast<std::uint16_t>(target) < static_cast<std::uint16_t>(DwgVersion::kAc1027);
    objects::AcisPayloadMap acis_payloads;
    if (inline_acis) {
        std::vector<PrecheckFrameRef> acis_refs;
        acis_refs.reserve(order.size());
        for (const auto& r : order) acis_refs.push_back({r.handle, r.offset});
        if (!InlineAcisPayloadsForDowngrade(doc.sections, doc.objects, doc.source, target,
                                           acis_refs, &acis_payloads, diags)) {
            return false;
        }
    }

    std::vector<std::uint8_t> out;
    out.reserve(doc.objects.size());
    {
        const auto head_len = static_cast<std::size_t>(order.front().offset);
        if (head_len > 0 && head_len <= doc.objects.size()) {
            out.insert(out.end(), doc.objects.begin(),
                       doc.objects.begin() + static_cast<std::ptrdiff_t>(head_len));
        }
    }
    std::vector<std::pair<std::uint64_t, std::uint32_t>> new_pairs;    new_pairs.reserve(order.size());
    int reencoded = 0;
    int carried = 0;
    int rejected = 0;
    int named_reencoded = 0;
    int named_loss = 0;
    int rescan_reencoded = 0;
    int rescan_carried = 0;
    int proxy_built = 0;
    std::size_t src_end_max = 0;

    objects::LtypeTableOrder ltype_order;
    const objects::LtypeTableOrder* ltype_order_ptr = nullptr;
    if (doc.source == DwgVersion::kAc1032 || target == DwgVersion::kAc1032) {
        ltype_order = BuildLtypeOrder(doc.objects, doc.handle_pairs, doc.source, diags);
        ltype_order_ptr = &ltype_order;
    }

    objects::EntityChainStampMap chain_stamps;
    const objects::EntityChainStampMap* chain_stamps_ptr = nullptr;
    if (target == DwgVersion::kAc1015 && IsR2010Plus(doc.source) &&
        std::getenv("DWG_R2K_CHAIN_STAMP_OFF") == nullptr) {
        chain_stamps = BuildR2000EntityChains(doc.objects, doc.handle_pairs, doc.source, diags);
        if (!chain_stamps.empty()) {
            chain_stamps_ptr = &chain_stamps;
            diags.Info("跨版本转换：AC1015 实体链戳记 " + std::to_string(chain_stamps.size()) +
                       " 枚（按源块头 owned 盘上序合成 prev/next）");
        }
    }

    auto hex_handle = [](std::uint64_t v) {
        std::string s;
        for (; v != 0; v >>= 4) s.push_back("0123456789ABCDEF"[v & 0xF]);
        std::reverse(s.begin(), s.end());
        return s.empty() ? std::string("0") : s;
    };

    const bool cross_header_family = IsR2010Plus(doc.source) != IsR2010Plus(target);

    std::map<std::int16_t, int> cross_family_carried;

    std::map<std::int16_t, std::vector<std::uint64_t>> cross_family_handles;
    const auto note_cross_carried = [&](std::int16_t code, std::uint64_t handle) {
        ++cross_family_carried[code];
        if (cross_family_handles[code].size() < 6) cross_family_handles[code].push_back(handle);
    };

    std::map<std::uint64_t, std::pair<std::uint64_t, std::uint64_t>> vp_neighbors;
    if (target == DwgVersion::kAc1015 && doc.source != DwgVersion::kAc1015) {
        std::vector<std::uint64_t> vps;
        for (const auto& f : order) {
            if (f.offset >= doc.objects.size()) continue;
            const auto head = std::span<const std::uint8_t>(doc.objects).subspan(f.offset);
            if (ReadFrameTypeCode(head, doc.source) == 0x22) vps.push_back(f.handle);
        }
        std::sort(vps.begin(), vps.end());
        for (std::size_t i = 0; i < vps.size(); ++i) {
            const std::uint64_t prev = i > 0 ? vps[i - 1] : 0;
            const std::uint64_t next = i + 1 < vps.size() ? vps[i + 1] : 0;
            vp_neighbors[vps[i]] = {prev, next};
        }
    }

    objects::ViewportVxStampMap vx_stamps_store;
    const objects::ViewportVxStampMap* vx_stamps_ptr = nullptr;
    if (vx_plan != nullptr && vx_plan->active() && std::getenv("DWG_R2K_VX_OFF") == nullptr) {
        for (const std::uint64_t handle : vx_plan->all_viewports) {
            objects::ViewportVxStamp stamp;
            stamp.layer_zero_handle = vx_plan->layer_zero_handle;
            const auto rec = vx_plan->viewport_to_record.find(handle);
            if (rec != vx_plan->viewport_to_record.end()) {
                stamp.record_handle = rec->second;
                stamp.paper_space = true;
            }
            const auto nb = vp_neighbors.find(handle);
            if (nb != vp_neighbors.end()) {
                stamp.prev = nb->second.first;
                stamp.next = nb->second.second;
            }
            vx_stamps_store.emplace(handle, stamp);
        }
        vx_stamps_ptr = &vx_stamps_store;
    }
    std::map<std::uint64_t, std::pair<std::int16_t, std::uint32_t>> replace499;

    stats.prune = prune_counts.Total();
    stats.prune_appid = prune_counts.appid;
    stats.prune_xrecord = prune_counts.xrecord;
    stats.prune_dict = prune_counts.dict;
    const std::size_t pruned_n = drop_handles.size() - drop_before_prune;
    if (pruned_n > 0) {
        stats.notes.push_back("R2013+ 裁剪：剔除 " + std::to_string(pruned_n) +
                              " 个对象（对账下移）");
    }

    std::set<std::uint64_t> neutralize_handles;
    if (IsR2010Plus(doc.source) && !IsR2010Plus(target)) {
        for (const auto& f : order) {

            if (!f.mapped || f.handle == 0) continue;
            if (f.offset >= doc.objects.size()) continue;
            const auto head = std::span<const std::uint8_t>(doc.objects).subspan(f.offset);
            const std::int16_t t = ReadFrameTypeCode(
                head.first(std::min<std::size_t>(16, head.size())), doc.source);
            if (t < 500) continue;
            std::string name(classes.NameOf(t));
            for (auto& c : name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            if (name.rfind("ACDBASSOC", 0) == 0 || name == "SUN" ||
                (t == 551 || t == 552) && name == "TCH_DBCONFIG") {
                neutralize_handles.insert(f.handle);
                stats.notes.push_back("t1132：" + name + " 目标档无承载，按已擦除空帧中和（h=0x" +
                                      hex_handle(f.handle) + "）");
            }
        }
    }

    const bool legacy_zero_handle_map =
        std::getenv("DWG_T1164_LEGACY_ZERO_HANDLE_MAP") != nullptr;
    const auto add_erased_pair = [&](const FrameRef& f) {
        if (!f.mapped && !legacy_zero_handle_map) return;
        new_pairs.emplace_back(f.handle, static_cast<std::uint32_t>(out.size()));
    };

    const auto note_skip_range = [&](std::size_t ms) {
        if (ms >= doc.objects.size()) return;
        skip_ranges.emplace_back(ms, ComputeSourceFrameEnd(doc.objects, doc.source, ms));
    };
    std::size_t f_index = 0;
    for (const auto& f : order) {
        const std::size_t frame_index = f_index++;
        if (!drop_handles.empty() && drop_handles.count(f.handle) != 0) {
            diags.Info("t1077: 按 DWG_T1077_DROP_HANDLES_FILE 丢弃帧 h=0x" + hex_handle(f.handle));
            note_skip_range(f.offset);
            continue;
        }
        if (f.offset >= doc.objects.size()) {
            diags.Warn("跨版本转换：帧偏移越界（句柄 " + std::to_string(f.handle) + "）");
            ++rejected;
            continue;
        }
        const auto ms_start = static_cast<std::size_t>(f.offset);

        if (!neutralize_handles.empty() && neutralize_handles.count(f.handle) != 0) {
            add_erased_pair(f);
            out.push_back(0);
            out.push_back(0);
            ++carried;
            if (!f.mapped) ++rescan_carried;
            note_skip_range(ms_start);
            continue;
        }

        {
            const auto fs = std::span<const std::uint8_t>(doc.objects).subspan(ms_start);
            const std::int16_t rt499 = ReadFrameTypeCode(
                fs.first(std::min<std::size_t>(16, fs.size())), doc.source);
            TraceHandleTypeCode(f.handle, rt499, classes);

            if (static_cast<std::uint16_t>(target) < static_cast<std::uint16_t>(DwgVersion::kAc1021) &&
                !f.mapped && (rt499 == 531 || rt499 == 532)) {
                add_erased_pair(f);
                out.push_back(0);
                out.push_back(0);
                ++carried;
                if (!f.mapped) ++rescan_carried;
                note_skip_range(ms_start);
                continue;
            }
            if (static_cast<std::uint16_t>(target) < static_cast<std::uint16_t>(DwgVersion::kAc1024) && rt499 == 499) {

                add_erased_pair(f);
                out.push_back(0);
                out.push_back(0);
                ++carried;
                if (!f.mapped) ++rescan_carried;
                note_skip_range(ms_start);
                continue;
            }
            {

                std::string nm533;
                if (rt499 >= 500 && !classes.Empty()) nm533 = classes.NameOf(rt499);
                const bool is_datatable =
                    rt499 == 533 || nm533.find("DATATABLE") != std::string::npos ||
                    nm533.find("DATATABLE") != std::string::npos;
                bool dt = is_datatable;
                if (!dt) {
                    std::string up = nm533;
                    for (auto& c : up) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
                    dt = up.find("DATATABLE") != std::string::npos;
                }

                const bool dt_no_carrier =
                    static_cast<std::uint16_t>(target) < static_cast<std::uint16_t>(DwgVersion::kAc1024) ||
                    (!IsR2010Plus(doc.source) && IsR2010Plus(target));
                if (dt_no_carrier && dt) {

                    stats.notes.push_back("t1107：源 DataTable（h=0x" + hex_handle(f.handle) +
                                          "）目标档无承载，按 MS=0 已擦除空帧（帧/对象计数守恒、AUDIT 不计）");
                    add_erased_pair(f);
                    out.push_back(0);
                    out.push_back(0);
                    ++carried;
                    if (!f.mapped) ++rescan_carried;
                    note_skip_range(ms_start);
                    continue;
                }
            }
            if (target >= DwgVersion::kAc1027 && rt499 == 499) {
                if (!RebuildAndRecordProxy499(doc.objects, ms_start, doc.source, target,
                                              f.handle, diags, replace499)) {
                    return false;
                }
            }
        }

        if (FrameDroppedByDebugHook(doc.objects, ms_start, frame_index, doc.source, f.handle,
                                    diags)) {
            note_skip_range(ms_start);
            continue;
        }
        src_end_max =
            std::max(src_end_max, ComputeSourceFrameEnd(doc.objects, doc.source, ms_start));

        auto add_pair = [&](std::uint64_t handle) {
            if (f.mapped) new_pairs.emplace_back(handle, static_cast<std::uint32_t>(out.size()));
        };

        {
            const auto raw_span = std::span<const std::uint8_t>(doc.objects).subspan(ms_start);
            const std::int16_t raw_t0 = ReadFrameTypeCode(
                raw_span.first(std::min<std::size_t>(16, raw_span.size())), doc.source);
            const bool target_r2010 = target == DwgVersion::kAc1027 ||
                                      target == DwgVersion::kAc1032;

            const bool source_r2010 = doc.source == DwgVersion::kAc1027 ||
                                      doc.source == DwgVersion::kAc1032;
            const bool raw_arc = raw_t0 == 551 && class_name_is(raw_t0, "ARCALIGNEDTEXT");
            if (target_r2010 && source_r2010 && (raw_t0 == 499 || raw_arc)) {
                add_pair(f.handle);
                const std::size_t end =
                    ComputeSourceFrameEnd(doc.objects, doc.source, ms_start);
                out.insert(out.end(), doc.objects.begin() + ms_start,
                           doc.objects.begin() + end);
                ++carried;
                if (!f.mapped) ++rescan_carried;
                continue;
            }
        }
        if (const auto it499 = replace499.find(f.handle); it499 != replace499.end()) {
            std::string proxy_why9;
            const std::span<const std::uint8_t> no_blob9;
            const auto fs9 = std::span<const std::uint8_t>(doc.objects).subspan(ms_start);
            auto proxy9 = objects::BuildMinimalProxyFrame(
                fs9, doc.source, target, objects::kProxyObjectTypeCode, it499->second.first,
                it499->second.second, no_blob9, no_blob9, 0, &proxy_why9);
            if (!proxy9) {
                diags.Error("t1096：源 499 最小代理重发失败 h=0x" + hex_handle(f.handle) + "：" +
                            proxy_why9);
                return false;
            }
            add_pair(f.handle);
            out.insert(out.end(), proxy9->begin(), proxy9->end());
            ++reencoded;
            if (!f.mapped) ++rescan_reencoded;
            continue;
        }

        if (auto direct = LoadInjectedFrame(f.handle)) {
            diags.Info("跨版本转换：帧直接注入（h=0x" + hex_handle(f.handle) + "，" +
                       std::to_string(direct->size()) + "B）");
            add_pair(f.handle);
            out.insert(out.end(), direct->begin(), direct->end());
            ++reencoded;
            if (!f.mapped) ++rescan_reencoded;
            continue;
        }

        {
            const auto frame_span = std::span<const std::uint8_t>(doc.objects).subspan(ms_start);
            const std::int16_t raw_t = ReadFrameTypeCode(
                frame_span.first(std::min<std::size_t>(16, frame_span.size())), doc.source);
            const bool arc = class_name_is(raw_t, "ARCALIGNEDTEXT");

            if (std::getenv("DWG_T1077_CARRY_CUSTOM") != nullptr && arc) {

                if (TryCarryCustomObject(doc.objects, ms_start,
                                         ComputeSourceFrameEnd(doc.objects, doc.source, ms_start),
                                         raw_t, f.handle, f.mapped, out, new_pairs, diags)) {
                    ++carried;
                    if (!f.mapped) ++rescan_carried;
                    continue;
                }
            }
        }

        {
            const auto frame_span = std::span<const std::uint8_t>(doc.objects).subspan(ms_start);
            const std::int16_t raw_t = ReadFrameTypeCode(
                frame_span.first(std::min<std::size_t>(16, frame_span.size())), doc.source);
            const bool arc = class_name_is(raw_t, "ARCALIGNEDTEXT");
const bool tch = class_name_is(raw_t, "TCH_DBCONFIG");
            (void)tch;

            if ((target >= DwgVersion::kAc1027 || target == DwgVersion::kAc1021) && arc) {
                std::string proxy_why;
                std::string proxy_note;
                auto proxy = BuildArcTextProxy(
                    frame_span, doc.source, target, raw_t, &classes, &proxy_why, &proxy_note);
                if (!proxy.has_value()) {
                    diags.Error("跨版本转换：复杂自定义对象代理化失败（h=0x" +
                                hex_handle(f.handle) + " type=" + std::to_string(raw_t) +
                                "）：" + proxy_why + "，整份具名拒（不半写）");
                    return false;
                }
                if (!proxy->empty()) {
                    if (!proxy_note.empty()) diags.Info(proxy_note);
                    add_pair(f.handle);
                    out.insert(out.end(), proxy->begin(), proxy->end());
                    ++reencoded;
                    ++proxy_built;
                    if (!f.mapped) ++rescan_reencoded;
                    continue;
                }

            }

            const bool pre2010_proxy =
                target == DwgVersion::kAc1021 || target == DwgVersion::kAc1015 ||
                target == DwgVersion::kAc1018;
            if (pre2010_proxy && (arc || (target == DwgVersion::kAc1021 && tch))) {
                const std::int16_t proxy_type =
                    arc ? objects::kProxyEntityTypeCode : objects::kProxyObjectTypeCode;
                std::string proxy_why;
                auto proxy = BuildAc1021CustomObjectProxy(frame_span, doc.source, target,
                                                          raw_t, classes, f.handle, proxy_type,
                                                          &proxy_why);
                if (!proxy) {
                    diags.Error("跨版本转换：AC1021 代理化失败 h=0x" + hex_handle(f.handle) +
                                " type=" + std::to_string(raw_t) + "：" + proxy_why +
                                "，整份具名拒（不半写）");
                    return false;
                }
                diags.Info("跨版本转换：AC1021 代理化 h=0x" + hex_handle(f.handle) +
                           " type=" + std::to_string(raw_t) + " → " +
                           std::to_string(proxy_type));
                add_pair(f.handle);
                out.insert(out.end(), proxy->begin(), proxy->end());
                ++reencoded;
                ++proxy_built;
                if (!f.mapped) ++rescan_reencoded;
                continue;
            }
        }

        {

            auto named = objects::ReencodeNamedObjectFrame(doc.objects, ms_start, doc.source,
                                                          target, &classes, &doc.handle_pairs,
                                                          ltype_order_ptr, doc.legacy_codepage,
                                                          &neutralize_handles);
            if (named.status == objects::NamedObjectStatus::kReencoded) {

                for (const auto& loss : named.design_loss) {
                    diags.Warn("跨版本转换 design_loss（h=0x" + hex_handle(f.handle) +
                               " type=" + std::to_string(named.canonical_type_code) + "）：" +
                               loss.field + "=" + loss.source_value + "（" + loss.reason + "）");
                }
                add_pair(f.handle);

                apply_class_rekey(named.bytes, target);
                out.insert(out.end(), named.bytes.begin(), named.bytes.end());
                ++reencoded;
                ++named_reencoded;

                if (!named.note.empty()) {
                    ++named_loss;
                    diags.Info("跨版本转换：非实体对象帧具名损失（h=0x" +
                               hex_handle(f.handle) + " type=" +
                               std::to_string(named.canonical_type_code) + "）：" + named.note);
                }
                if (!f.mapped) ++rescan_reencoded;
                continue;
            }
            if (named.status == objects::NamedObjectStatus::kRefused) {
                diags.Error("跨版本转换：非实体对象帧具名拒（h=0x" + hex_handle(f.handle) +
                            (f.mapped ? "" : " 映射外补扫帧") +
                            " type=" + std::to_string(named.canonical_type_code) +
                            " 原始码=" + std::to_string(named.raw_type_code) + "，" +
                            std::string(GetVersionName(doc.source)) + " → " +
                            std::string(GetVersionName(target)) + "）：" + named.why);
                return false;
            }
        }
        auto checked = objects::ReencodeEntityFrameToChecked(
            doc.objects, ms_start, doc.source, target, diags, nullptr, &classes,
            doc.legacy_codepage, inline_acis ? &acis_payloads : nullptr, chain_stamps_ptr,
            vx_stamps_ptr);
        if (checked.status == objects::EntityFrameReencodeStatus::kRefused) {

            diags.Error("跨版本转换：实体帧具名拒（h=0x" + hex_handle(f.handle) +
                        (f.mapped ? "" : " 映射外补扫帧") +
                        "，" + std::string(GetVersionName(doc.source)) + " → " +
                        std::string(GetVersionName(target)) + "）：" + checked.why);
            return false;
        }
        std::optional<objects::ReencodedFrame> frame_holder;
        if (checked.status == objects::EntityFrameReencodeStatus::kReencoded) {
            frame_holder = std::move(checked.frame);
        }
        auto& frame = frame_holder;
        if (!frame) {

            diags.Info("跨版本转换：实体帧射程外/解析失败，原样携带（h=0x" +
                       hex_handle(f.handle) + "）：" + checked.why);

            {
                const auto head_len = std::min<std::size_t>(
                    16, doc.objects.size() > ms_start ? doc.objects.size() - ms_start : 0);
                const std::int16_t tcode = ReadFrameTypeCode(
                    std::span<const std::uint8_t>(doc.objects).subspan(ms_start, head_len),
                    doc.source);
                if (tcode == 1 || tcode == 2 || tcode == 3) {
                    diags.Error(std::string("跨版本转换：TEXT/ATTRIB/ATTDEF 帧（h=0x") +
                                hex_handle(f.handle) + " type=" + std::to_string(tcode) + "）" +
                                std::string(GetVersionName(doc.source)) + " → " +
                                std::string(GetVersionName(target)) +
                                " 跨档重编码失败（串承载/信封换档），整份具名拒");
                    return false;
                }
            }

            if (inline_acis && acis_payloads.find(f.handle) != acis_payloads.end()) {
                diags.Error("跨版本转换：ACIS 外置负载未能内嵌回目标帧（h=0x" +
                            hex_handle(f.handle) + "），整份具名拒（详见上一条族内诊断）");
                return false;
            }

            const auto head_len = std::min<std::size_t>(
                16, doc.objects.size() > ms_start ? doc.objects.size() - ms_start : 0);
            const std::int16_t tcode = ReadFrameTypeCode(
                std::span<const std::uint8_t>(doc.objects).subspan(ms_start, head_len),
                doc.source);
            const std::int16_t canon =
                (tcode >= 500 && !classes.NameOf(tcode).empty()) ? classes.Normalize(tcode)
                                                                 : tcode;
            const bool table_family = tcode == 530 || tcode == 531 || tcode == 532 ||
                                      canon == 530 || canon == 531 || canon == 532;

            if (table_family && IsR2010Plus(doc.source) && !IsR2010Plus(target)) {
                diags.Error(std::string("跨版本转换：TABLE 族帧（h=0x") + hex_handle(f.handle) +
                            " type=" + std::to_string(canon) + "）" +
                            std::string(GetVersionName(doc.source)) + " → " +
                            std::string(GetVersionName(target)) +
                            " 厚→薄投影未通过（具名拒见前条诊断），整份具名拒");
                return false;
            }

            const bool dimension_family =
                canon >= objects::kTypeDimensionFirst && canon <= objects::kTypeDimensionLast;
            if (dimension_family) {
                diags.Error(std::string("跨版本转换：DIMENSION 帧（h=0x") +
                            hex_handle(f.handle) +
                            " type=" + std::to_string(canon) + "）" +
                            std::string(GetVersionName(doc.source)) + " → " +
                            std::string(GetVersionName(target)) +
                            " 跨档重编码失败（具名拒见前条诊断），整份具名拒");
                return false;
            }

            const auto head_len_cross = std::min<std::size_t>(
                16, doc.objects.size() > ms_start ? doc.objects.size() - ms_start : 0);
            const std::int16_t raw_cross_code = ReadFrameTypeCode(
                std::span<const std::uint8_t>(doc.objects).subspan(ms_start, head_len_cross),
                doc.source);
            bool bridge_effective = false;

            std::size_t consumed = 0;
            std::uint32_t size = 0;
            bool ok = false;
            {

                std::uint32_t r = 0;
                std::size_t p2 = ms_start;
                for (int shift = 0; shift <= 15; shift += 15) {
                    if (p2 + 2 > doc.objects.size()) break;
                    const std::uint16_t w2 = static_cast<std::uint16_t>(
                        doc.objects[p2] | (doc.objects[p2 + 1] << 8));
                    p2 += 2;
                    if ((w2 & 0x8000) == 0) {
                        r |= static_cast<std::uint32_t>(w2) << shift;
                        size = r;
                        consumed = p2 - ms_start;
                        ok = true;
                        break;
                    }
                    r |= static_cast<std::uint32_t>(w2 & 0x7FFF) << shift;
                }
            }
            if (!ok) {
                ++rejected;
                continue;
            }
            if (size == 0) {

                if (f.offset == 0) {
                    ++rejected;
                    continue;
                }
                std::vector<std::uint8_t> empty_ms(
                    doc.objects.begin() + static_cast<std::ptrdiff_t>(ms_start),
                    doc.objects.begin() + static_cast<std::ptrdiff_t>(ms_start + consumed));
                add_pair(f.handle);
                out.insert(out.end(), empty_ms.begin(), empty_ms.end());
                ++carried;
                if (!f.mapped) ++rescan_carried;
                continue;
            }

            std::size_t frame_len = consumed + size + 2;
            if (IsR2010Plus(doc.source)) {
                std::size_t p3 = ms_start + consumed;
                while (p3 < doc.objects.size() && (doc.objects[p3] & 0x80) != 0) ++p3;
                if (p3 < doc.objects.size()) ++p3;
                frame_len = (p3 - ms_start) + size + 2;
            }
            if (ms_start + frame_len > doc.objects.size()) {
                ++rejected;
                continue;
            }
            std::vector<std::uint8_t> carried_bytes(
                doc.objects.begin() + static_cast<std::ptrdiff_t>(ms_start),
                doc.objects.begin() + static_cast<std::ptrdiff_t>(ms_start + frame_len));

            if (cross_header_family && IsR2010Plus(doc.source) &&
                format::IsBridgeableFrameClass(classes, raw_cross_code)) {
                std::string why;
                const auto lane = target == DwgVersion::kAc1015
                                      ? format::BridgeTargetLane::kR2000
                                      : (target == DwgVersion::kAc1018
                                             ? format::BridgeTargetLane::kR2004
                                             : format::BridgeTargetLane::kR2007);
                auto bridged = format::BridgeFrameHeadFamily(carried_bytes, &why, lane);
                if (!bridged) {
                    diags.Error("跨版本转换：" + std::string(classes.NameOf(raw_cross_code)) +
                                " 帧（h=0x" + hex_handle(f.handle) +
                                "）帧头族桥接失败（" + why +
                                "），该帧具名拒（不回落原样搬）");
                    ++rejected;
                    continue;
                }
                carried_bytes = std::move(*bridged);
                bridge_effective = true;
                stats.notes.push_back(std::string(classes.NameOf(raw_cross_code)) +
                                      " 帧头族桥接（h=0x" +
                                      hex_handle(f.handle) + "，R2010+ → pre-R2010）");
            }

            if (cross_header_family && !IsR2010Plus(doc.source) &&
                format::IsUpBridgeableFrameClass(classes, raw_cross_code)) {
                std::string why;
                auto bridged = format::BridgeFrameHeadFamilyUp(carried_bytes, &why, target);
                if (!bridged) {
                    diags.Error("跨版本转换：" + std::string(classes.NameOf(raw_cross_code)) +
                                " 帧（h=0x" + hex_handle(f.handle) +
                                "）升档帧头族桥接失败（" + why +
                                "），该帧具名拒（不回落原样搬）");
                    ++rejected;
                    continue;
                }
                carried_bytes = std::move(*bridged);
                bridge_effective = true;
                stats.notes.push_back(std::string(classes.NameOf(raw_cross_code)) +
                                      " 升档帧头族桥接（h=0x" +
                                      hex_handle(f.handle) + "，pre-R2010 → R2010+）");
            }
            if (cross_header_family && !bridge_effective)
                note_cross_carried(raw_cross_code, f.handle);
            apply_class_rekey(carried_bytes, doc.source);
            add_pair(f.handle);
            out.insert(out.end(), carried_bytes.begin(), carried_bytes.end());
            ++carried;
            if (!f.mapped) ++rescan_carried;
            continue;
        }

        if (frame && target == DwgVersion::kAc1018 && IsR2007Plus(doc.source) &&
            (frame->type_code == 0x13 || frame->type_code == 0x12 ||
             frame->type_code == 0x11 || frame->type_code == 0x4D ||
             frame->type_code == 0x1B || frame->type_code == 0x1F ||
             frame->type_code == 0x07 || frame->type_code == 0x06 ||
             frame->type_code == 0x2D)) {
            try {
                io::BitReader tb(frame->bytes);
                (void)tb.ReadMS();
                const std::size_t type_byte = tb.BytePosition();
                (void)tb.ReadBS();
                const std::size_t type_bits = tb.BitPosition() - type_byte * 8;
                const std::uint32_t rl = tb.ReadRL();
                const std::int64_t ths = static_cast<std::int64_t>(type_byte) * 8 + rl;
                const std::int64_t tend = (static_cast<std::int64_t>(frame->bytes.size()) - 2) * 8;
                io::BitReader sb(doc.objects);
                sb.SeekBits(static_cast<std::int64_t>(ms_start) * 8);
                const std::uint32_t sms = sb.ReadMS();
                const std::size_t stype_byte = sb.BytePosition();
                const std::uint64_t umc = sb.ReadUMC();
                const std::size_t umc_len = sb.BytePosition() - stype_byte;
                const std::size_t obj_start = sb.BytePosition();
                (void)sb.ReadBOT();
                const std::size_t sframe_end = stype_byte + umc_len + sms + 2;
                const std::int64_t declared =
                    (static_cast<std::int64_t>(sframe_end) - 2 -
                     static_cast<std::int64_t>(obj_start)) *
                    8;
                const std::int64_t shs =
                    static_cast<std::int64_t>(obj_start) * 8 + declared -
                    static_cast<std::int64_t>(umc);
                if (ths > 0 && ths <= tend && shs > 0) {
                    const auto bit_at = [](std::span<const std::uint8_t> bytes,
                                           std::int64_t bit) {
                        return ((bytes[static_cast<std::size_t>(bit >> 3)] >>
                                 (7 - (bit & 7))) &
                                1) != 0;
                    };
                    if (!bit_at(doc.objects, shs - 1) && !bit_at(frame->bytes, ths - 1)) {
                        io::BitWriter w;
                        w.CopyBitsFrom(frame->bytes, 0, ths - 1);
                        w.CopyBitsFrom(frame->bytes, ths, tend - ths);
                        w.AlignByte();
                        std::vector<std::uint8_t> content = w.Take();
                        const std::uint32_t ms =
                            static_cast<std::uint32_t>(content.size()) - 2;
                        content[0] = static_cast<std::uint8_t>(ms & 0xFF);
                        content[1] = static_cast<std::uint8_t>((ms >> 8) & 0x7F);
                        objects::PatchRlBits(content, type_byte * 8 + type_bits, rl - 1);
                        content.push_back(0);
                        content.push_back(0);
                        objects::FinalizeFrameCrc(&content);
                        frame->bytes = std::move(content);
                    }
                }
            } catch (const io::BitStreamError&) {

            }
        }

        if (frame && target == DwgVersion::kAc1015 && doc.source != DwgVersion::kAc1015 &&
            frame->type_code == 0x22 && vx_stamps_ptr == nullptr) {
            const std::uint64_t h = frame->handle != 0 ? frame->handle : f.handle;
            const auto it = vp_neighbors.find(h);
            if (it != vp_neighbors.end()) {
                std::string vp_why;
                if (auto patched = objects::PatchViewportHandleStream(
                        frame->bytes, h, it->second.first, it->second.second, &vp_why)) {
                    frame->bytes = std::move(*patched);
                } else {
                    diags.Warn("跨版本转换：VIEWPORT 类型轴补形失败 h=0x" +
                               hex_handle(h) + "：" + vp_why);
                }
            }
        }

        const bool cross_family_out = !frame->in_scope && cross_header_family;
        add_pair(frame->handle != 0 ? frame->handle : f.handle);

        if (!f.mapped) {
            if (cross_family_out) ++rescan_carried;
            else ++rescan_reencoded;
        }

        apply_class_rekey(frame->bytes, target);
        if (std::getenv("DWG_CONVERT_TRACE_FRAME") != nullptr && f.handle <= 0x10) {
            std::string hex;
            for (std::size_t bi = 0; bi < std::min<std::size_t>(8, frame->bytes.size()); ++bi) {
                char buf[4];
                std::snprintf(buf, sizeof(buf), "%02x ", frame->bytes[bi]);
                hex += buf;
            }
            std::fprintf(stderr, "TRACE h=%llu t=%d len=%zu head=%s\n",
                         static_cast<unsigned long long>(f.handle),
                         static_cast<int>(frame->type_code), frame->bytes.size(), hex.c_str());
        }

        std::vector<std::uint8_t> to_append(frame->bytes.begin(), frame->bytes.end());

        if (std::getenv("DWG_T1077_TABLE_DROP_PREVIEW") != nullptr) {
            const std::int16_t raw_t = ReadFrameTypeCode(
                std::span<const std::uint8_t>(doc.objects).subspan(
                    ms_start, std::min<std::size_t>(16, doc.objects.size() - ms_start)),
                doc.source);
            if (raw_t == 530 || raw_t == 531 || raw_t == 532) {
                std::string preview_why;
                if (auto patched = objects::RebuildFrameWithoutPreview(
                        to_append, target, &preview_why)) {
                    to_append = std::move(*patched);
                } else {
                    diags.Warn("t1077: 表族去 preview 失败（h=0x" + hex_handle(f.handle) +
                               "）：" + preview_why);
                }
            }
        }

        const std::int16_t arcx_raw_code = ReadFrameTypeCode(
            std::span<const std::uint8_t>(doc.objects).subspan(
                ms_start, std::min<std::size_t>(16, doc.objects.size() - ms_start)),
            doc.source);
        bool bridge_effective = false;

        if (cross_header_family && IsR2010Plus(doc.source) &&
            format::IsBridgeableFrameClass(classes, arcx_raw_code)) {
            std::string why;
            const auto lane = target == DwgVersion::kAc1015
                                  ? format::BridgeTargetLane::kR2000
                                  : (target == DwgVersion::kAc1018
                                         ? format::BridgeTargetLane::kR2004
                                         : format::BridgeTargetLane::kR2007);
            auto bridged = format::BridgeFrameHeadFamily(to_append, &why, lane);
            if (!bridged) {
                diags.Error("跨版本转换：" + std::string(classes.NameOf(arcx_raw_code)) +
                            " 帧（h=0x" + hex_handle(f.handle) +
                            "）帧头族桥接失败（" + why +
                            "）——整份具名拒（不回落原样搬）");
                return false;
            }
            bridge_effective = true;
            stats.notes.push_back(std::string(classes.NameOf(arcx_raw_code)) +
                                  " 帧头族桥接（h=0x" + hex_handle(f.handle) +
                                  "，R2010+ → pre-R2010）");
            to_append = std::move(*bridged);
        }

        if (cross_header_family && !IsR2010Plus(doc.source) &&
            format::IsUpBridgeableFrameClass(classes, arcx_raw_code)) {
            std::string why;
            auto bridged = format::BridgeFrameHeadFamilyUp(to_append, &why, target);
            if (!bridged) {
                diags.Error("跨版本转换：" + std::string(classes.NameOf(arcx_raw_code)) +
                            " 帧（h=0x" + hex_handle(f.handle) +
                            "）升档帧头族桥接失败（" + why +
                            "）——整份具名拒（不回落原样搬）");
                return false;
            }
            bridge_effective = true;
            stats.notes.push_back(std::string(classes.NameOf(arcx_raw_code)) +
                                  " 升档帧头族桥接（h=0x" + hex_handle(f.handle) +
                                  "，pre-R2010 → R2010+）");
            to_append = std::move(*bridged);
        }
        if (cross_family_out && !bridge_effective) note_cross_carried(arcx_raw_code, f.handle);
        out.insert(out.end(), to_append.begin(), to_append.end());
        if (cross_family_out) ++carried;
        else ++reencoded;
    }

    {
        const std::size_t tail_start = std::min(src_end_max, doc.objects.size());
        if (tail_start < doc.objects.size()) {
            if (skip_ranges.empty()) {
                out.insert(out.end(),
                           doc.objects.begin() + static_cast<std::ptrdiff_t>(tail_start),
                           doc.objects.end());
            } else {
                std::vector<std::pair<std::size_t, std::size_t>> ranges = skip_ranges;
                std::sort(ranges.begin(), ranges.end());
                std::vector<std::pair<std::size_t, std::size_t>> merged;
                for (const auto& [b, e] : ranges) {
                    if (!merged.empty() && b <= merged.back().second) {
                        merged.back().second = std::max(merged.back().second, e);
                    } else {
                        merged.emplace_back(b, e);
                    }
                }
                std::size_t cursor = tail_start;
                for (const auto& [b, e] : merged) {
                    const std::size_t lo = std::max(b, tail_start);
                    const std::size_t hi = std::min(e, doc.objects.size());
                    if (lo >= hi) continue;
                    if (cursor < lo) {
                        out.insert(out.end(),
                                   doc.objects.begin() + static_cast<std::ptrdiff_t>(cursor),
                                   doc.objects.begin() + static_cast<std::ptrdiff_t>(lo));
                    }
                    cursor = std::max(cursor, hi);
                }
                if (cursor < doc.objects.size()) {
                    out.insert(out.end(),
                               doc.objects.begin() + static_cast<std::ptrdiff_t>(cursor),
                               doc.objects.end());
                }
            }
        }
    }

    if (vx_plan != nullptr && vx_plan->active()) {
        AppendR2000VxObjects(&out, &new_pairs, *vx_plan, stats);
    }
    if (objects::eed_up::HasFallback()) {
        diags.Error("跨版本转换：升级向 EED 重编失败（" + objects::eed_up::LastFallback() +
                    "），整份具名拒（不允许静默产出带错帧）");
        return false;
    }
    if (objects::eed_down::HasFallback()) {
        diags.Error("跨版本转换：降码向 EED 重编失败（" + objects::eed_down::LastFallback() +
                    "），整份具名拒（不允许静默产出带错帧）");
        return false;
    }

    if (cross_header_family && !cross_family_carried.empty()) {
        diags.Error(BuildCrossFamilyRefusalMessage(cross_family_carried, cross_family_handles,
                                                   doc.source, target, classes, nullptr));
        return false;
    }
    doc.objects = std::move(out);
    doc.handle_pairs = std::move(new_pairs);

    if (const char* dump = std::getenv("DWG_CONVERT_DUMP_TARGET_OBJECTS"); dump != nullptr) {
        try {
            std::ofstream od(std::string(dump) + ".target.objects.bin", std::ios::binary);
            od.write(reinterpret_cast<const char*>(doc.objects.data()),
                     static_cast<std::streamsize>(doc.objects.size()));
            std::ofstream hd(std::string(dump) + ".target.handles.txt");
            for (const auto& [h, off] : doc.handle_pairs) {
                hd << std::hex << h << ' ' << std::dec << off << '\n';
            }
        } catch (...) {
            diags.Info("跨版本转换：目标对象流诊断导出失败（不影响转换）");
        }
    }

    FrameAccountInput account;
    account.reencoded = reencoded;
    account.carried = carried;
    account.rejected = rejected;
    account.named_reencoded = named_reencoded;
    account.named_loss = named_loss;
    account.rescan_reencoded = rescan_reencoded;
    account.rescan_carried = rescan_carried;
    account.proxy_built = proxy_built;
    account.class_rekeyed = class_rekeyed;
    account.frame_count = order.size();
    account.cross_family_carried = std::move(cross_family_carried);
    if (!FinalizeFrameAccount(account, doc.source, target, stats, diags, classes)) {
        return false;
    }
    return true;
}

}
