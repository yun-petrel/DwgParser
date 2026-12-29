#include "version_conversion_internal.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <optional>
#include <set>
#include <string>
#include <cstdint>
#include <map>
#include <span>
#include <utility>
#include <vector>

#include "dwg/core/format/acds_data_tree.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/model/entities/symbol_tables.hpp"
#include "dwg/core/objects/entity_frame_reencoder.hpp"
#include "dwg/core/objects/entity_common_section.hpp"
#include "dwg/core/objects/object_head_writer.hpp"
#include "../objects/named_object_reencoder_internal.hpp"
#include "dwg/core/objects/minimal_proxy_frame.hpp"
#include "dwg/core/objects/proxy_graphics_transcode.hpp"
#include "dwg/core/objects/named_object_reencoder.hpp"
#include "dwg/core/objects/object_walker.hpp"
#include "dwg/core/objects/reader/entity_reader.hpp"

namespace dwg::core::version_conversion_detail {

std::int16_t ReadFrameTypeCode(std::span<const std::uint8_t> frame, DwgVersion version) {
    std::size_t pos = 0;
    for (int shift = 0; shift <= 15; shift += 15) {
        if (pos + 2 > frame.size()) return 0;
        const std::uint16_t w = static_cast<std::uint16_t>(frame[pos] | (frame[pos + 1] << 8));
        pos += 2;
        if ((w & 0x8000) == 0) break;
    }
    io::BitReader br(frame);
    br.SeekBits(static_cast<std::int64_t>(pos) * 8);
    try {
        if (IsR2010Plus(version)) {
            (void)br.ReadUMC();
            return br.ReadBOT();
        }
        return br.ReadBS();
    } catch (const io::BitStreamError&) {
        return 0;
    }
}

std::size_t ComputeSourceFrameEnd(std::span<const std::uint8_t> objects, DwgVersion source,
                                  std::size_t ms_start) {
    std::size_t p = ms_start;
    std::uint32_t size = 0;
    bool ok = false;
    for (int shift = 0; shift <= 15; shift += 15) {
        if (p + 2 > objects.size()) break;
        const std::uint16_t w =
            static_cast<std::uint16_t>(objects[p] | (objects[p + 1] << 8));
        p += 2;
        if ((w & 0x8000) == 0) {
            size |= static_cast<std::uint32_t>(w) << shift;
            ok = true;
            break;
        }
        size |= static_cast<std::uint32_t>(w & 0x7FFF) << shift;
    }
    if (!ok) return ms_start;
    std::size_t end = p + size + 2;
    if (IsR2010Plus(source)) {

        std::size_t q = p;
        while (q < objects.size() && (objects[q] & 0x80) != 0) ++q;
        if (q < objects.size()) ++q;
        end = q + size + 2;
    }
    return std::min(end, objects.size());
}

std::set<std::uint64_t> LoadDropHandlesFromEnv() {
    std::set<std::uint64_t> drop;
    const char* handles_file = std::getenv("DWG_T1077_DROP_HANDLES_FILE");
    if (handles_file == nullptr) return drop;
    std::ifstream hf(handles_file);
    std::string line;
    while (std::getline(hf, line)) {
        const auto pos = line.find_first_not_of(" \t\r\n");
        if (pos == std::string::npos) continue;
        const std::uint64_t h = std::strtoull(line.c_str() + pos, nullptr, 16);
        if (h != 0) drop.insert(h);
    }
    return drop;
}

namespace {

std::uint64_t HandleDistance(std::uint64_t a, std::uint64_t b) {
    return a > b ? a - b : b - a;
}

io::HandleReference ChainRef(std::uint64_t own, std::uint64_t target) {
    if (target == own + 1) return io::HandleReference{6, 0};
    if (own > 0 && target == own - 1) return io::HandleReference{8, 0};
    return io::HandleReference{4, target};
}

}

objects::LtypeTableOrder BuildLtypeOrder(
    std::span<const std::uint8_t> data,
    const std::vector<std::pair<std::uint64_t, std::uint32_t>>& handle_map, DwgVersion source,
    Diagnostics& diags) {
    objects::LtypeTableOrder order;
    const auto walked = objects::WalkObjects(data, handle_map, source, diags);
    auto reader = objects::EntityReader::ForVersion(source);
    for (const auto& frame : walked.frames) {
        if (frame.TypeCode() != 0x38) continue;
        const auto decoded = reader->Decode(data, frame, diags);
        const auto* ctl = dynamic_cast<const SymbolTableControlObject*>(decoded.entity.get());
        if (ctl == nullptr || ctl->Kind() != SymbolTableKind::kLtype) continue;
        order.entries = ctl->Entries();
        const auto& extra = ctl->ExtraRefs();
        if (extra.size() >= 1) order.byblock = extra[0];
        if (extra.size() >= 2) order.bylayer = extra[1];
        break;
    }
    return order;
}

objects::EntityChainStampMap BuildR2000EntityChains(
    std::span<const std::uint8_t> objects,
    const std::vector<std::pair<std::uint64_t, std::uint32_t>>& handle_pairs,
    DwgVersion source, Diagnostics& diags) {
    objects::EntityChainStampMap out;
    const auto walked = objects::WalkObjects(objects, handle_pairs, source, diags);
    std::map<std::uint64_t, std::int16_t> frame_types;
    for (const auto& frame : walked.frames) {
        if (frame.Handle() != 0) frame_types.emplace(frame.Handle(), frame.TypeCode());
    }

    const auto chain_family = [](std::int16_t t) {
        return t == 0x01 || t == 0x11 || t == 0x12 || t == 0x13 || t == 0x4D;
    };
    auto reader = objects::EntityReader::ForVersion(source);
    for (const auto& frame : walked.frames) {
        if (frame.TypeCode() != 0x31) continue;
        const auto decoded = reader->Decode(objects, frame, diags);
        const auto* header = dynamic_cast<const BlockHeaderObject*>(decoded.entity.get());
        if (header == nullptr) continue;
        const auto& owned = header->OwnedHandles();
        const std::size_t n = owned.size();
        if (n == 0 || n > 4096) continue;
        bool homogeneous = true;
        for (const std::uint64_t h : owned) {
            const auto it = frame_types.find(h);
            if (it == frame_types.end() || !chain_family(it->second)) {
                homogeneous = false;
                break;
            }
        }
        if (!homogeneous) continue;
        for (std::size_t i = 0; i < n; ++i) {
            const std::uint64_t h = owned[i];
            if (h == 0) continue;
            objects::EntityChainStamp stamp;
            if (n == 1) {
                stamp.no_links = false;
                stamp.prev = io::HandleReference{4, 0};
                stamp.next = io::HandleReference{4, 0};
            } else if (i == 0) {
                stamp.no_links = false;
                stamp.prev = io::HandleReference{4, 0};
                stamp.next = ChainRef(h, owned[1]);
            } else if (i + 1 == n) {
                stamp.no_links = false;
                stamp.prev = ChainRef(h, owned[i - 1]);
                stamp.next = io::HandleReference{4, 0};
            } else if (HandleDistance(h, owned[i - 1]) == 1 &&
                       HandleDistance(h, owned[i + 1]) == 1) {
                stamp.no_links = true;
            } else {
                stamp.no_links = false;
                stamp.prev = ChainRef(h, owned[i - 1]);
                stamp.next = ChainRef(h, owned[i + 1]);
            }
            out.emplace(h, stamp);
        }
    }
    return out;
}

std::optional<std::vector<std::uint8_t>> BuildArcTextProxy(
    std::span<const std::uint8_t> source_frame, DwgVersion source, DwgVersion target,
    std::int16_t raw_type_code, const format::ClassTable* classes, std::string* why,
    std::string* note) {

    if (why != nullptr) why->clear();
    if (note != nullptr) note->clear();
    const auto hex_handle = [](std::uint64_t v) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%llX", static_cast<unsigned long long>(v));
        return std::string(buf);
    };

    const format::ClassRecord* rec = nullptr;
    if (classes != nullptr) {
        for (const auto& r : classes->Records()) {
            if (r.number == raw_type_code) {
                rec = &r;
                break;
            }
        }
    }
    if (rec == nullptr) {
        if (why != nullptr) {
            *why = "类表里查不到该 per-file 类号（type=" + std::to_string(raw_type_code) +
                   "），无法固定 class_id/version";
        }

        return std::nullopt;
    }

    const std::int16_t proxy_type = objects::kProxyEntityTypeCode;

    const std::uint32_t proxy_version = 0x00E2001Du;
    std::vector<std::uint8_t> graphics_blob;
    std::vector<std::uint8_t> data_blob;
    const auto load_blob = [](const char* env, std::vector<std::uint8_t>* out) {
        const char* path = std::getenv(env);
        if (path == nullptr || *path == '\0') return true;
        std::ifstream f(path, std::ios::binary);
        if (!f) return false;
        out->assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
        return true;
    };
    if (!load_blob("DWG_T1077_PROXY_GRAPHICS_FILE", &graphics_blob)) {
        if (why != nullptr) *why = "代理图形实验文件读不进（DWG_T1077_PROXY_GRAPHICS_FILE）";
        return std::nullopt;
    }
    if (!load_blob("DWG_T1077_PROXY_DATA_FILE", &data_blob)) {
        if (why != nullptr) *why = "代理原始数据实验文件读不进（DWG_T1077_PROXY_DATA_FILE）";
        return std::nullopt;
    }

    if (graphics_blob.empty() &&
        static_cast<std::uint16_t>(target) <= static_cast<std::uint16_t>(DwgVersion::kAc1021)) {
        objects::EntityCommonSection sec;
        std::string detail;
        if (objects::TryParseEntityCommonSection(source_frame, 0, source, &sec, &detail) &&
            sec.common.has_preview) {
            const std::int64_t bits = sec.preview_end_bit - sec.preview_start_bit;
            const std::int64_t off = sec.preview_start_bit / 8;
            if (bits > 0 && bits % 8 == 0 && sec.preview_start_bit % 8 == 0 &&
                off + bits / 8 <= static_cast<std::int64_t>(source_frame.size())) {
                graphics_blob.assign(source_frame.begin() + static_cast<std::ptrdiff_t>(off),
                                     source_frame.begin() +
                                         static_cast<std::ptrdiff_t>(off + bits / 8));
            }
        }
        if (!graphics_blob.empty()) {
            std::string transcode_why;
            if (auto transcoded = objects::TranscodeProxyGraphicsForTarget(
                    graphics_blob, target, &transcode_why)) {
                graphics_blob = std::move(*transcoded);
            }
        }
    }
    const std::span<const std::uint8_t> graphics_span(graphics_blob);
    const std::span<const std::uint8_t> data_span(data_blob);
    std::int64_t data_bits = 0;
    if (const char* bits_env = std::getenv("DWG_T1077_PROXY_DATA_BITS"); bits_env != nullptr) {
        data_bits = std::strtoll(bits_env, nullptr, 10);
    }
    std::string proxy_why;
    auto proxy = objects::BuildMinimalProxyFrame(source_frame, source, target, proxy_type,
                                                 raw_type_code, proxy_version, graphics_span,
                                                 data_span, data_bits, &proxy_why);
    if (!proxy) {
        if (why != nullptr) {
            *why = "type=" + std::to_string(raw_type_code) + " → " +
                   std::to_string(proxy_type) + "：" + proxy_why;
        }
        return std::nullopt;
    }
    if (note != nullptr) {
        *note = "跨版本转换：复杂自定义对象代理化（type=" + std::to_string(raw_type_code) +
                " → " + std::to_string(proxy_type) + "，class_id=" +
                std::to_string(raw_type_code) + "，version=0x" + hex_handle(proxy_version) +
                "，graphics=" + std::to_string(graphics_blob.size()) + "B，data=" +
                std::to_string(data_blob.size()) + "B）";
    }
    return proxy;
}

bool FrameDroppedByDebugHook(std::span<const std::uint8_t> objects, std::size_t ms_start,
                             std::size_t frame_index, DwgVersion source, std::uint64_t handle,
                             Diagnostics& diags) {

    const char* drop_env = std::getenv("DWG_DROP_TYPES");
    const char* range_env = std::getenv("DWG_DROP_RANGE");
    if (range_env != nullptr) {
        const std::string r = range_env;
        const std::size_t comma = r.find(',');
        if (comma != std::string::npos) {
            const std::size_t drop_lo =
                static_cast<std::size_t>(std::atoi(r.substr(0, comma).c_str()));
            const std::size_t drop_hi =
                static_cast<std::size_t>(std::atoi(r.substr(comma + 1).c_str()));
            if (frame_index < drop_lo || frame_index > drop_hi) {
                diags.Info("t1052: 按 DWG_DROP_RANGE 丢弃帧 idx=" +
                           std::to_string(frame_index));
                return true;
            }
        }
    }
    if (drop_env != nullptr) {

        const std::int16_t raw_type =
            ReadFrameTypeCode(std::span<const std::uint8_t>(objects).subspan(ms_start), source);
        const std::string list = drop_env;
        std::size_t pos = 0;
        while (raw_type != 0 && pos <= list.size()) {
            const std::size_t next = list.find(',', pos);
            const std::string tok =
                list.substr(pos, next == std::string::npos ? std::string::npos : next - pos);
            if (!tok.empty() && std::atoi(tok.c_str()) == raw_type) {
                diags.Info("t1052: 按 DWG_DROP_TYPES 丢弃帧 h=0x" +
                           std::to_string(handle) + " type=" + std::to_string(raw_type));
                return true;
            }
            if (next == std::string::npos) break;
            pos = next + 1;
        }
    }
    return false;
}

bool RebuildProxy499Frame(std::span<const std::uint8_t> objects,
                          std::span<const std::uint8_t> frame_span, std::size_t ms_start,
                          DwgVersion source, DwgVersion target, std::uint64_t handle,
                          Diagnostics& diags, std::int16_t* class_id_out,
                          std::uint32_t* version_out, std::string* why) {

    if (why != nullptr) why->clear();
    const auto hex_handle = [](std::uint64_t v) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%llX", static_cast<unsigned long long>(v));
        return std::string(buf);
    };
    objects::named_object_detail::FrameEnvelope env499;
    std::string why499;
    objects::ObjectHead head499;
    if (!objects::named_object_detail::TryReadEnvelope(objects, ms_start, source, nullptr,
                                                       &env499, &why499) ||
        !objects::TryParseObjectHead(objects, env499.body_bit, source, &head499, &why499)) {
        diags.Error("t1096：源 499 公共头解不动 h=0x" + hex_handle(handle) + "：" + why499);
        return false;
    }
    std::int16_t class_id9 = 0;
    std::uint32_t ver9 = 0;
    std::int64_t data_bits9 = 0;
    {
        io::BitReader pb(objects);
        pb.SeekBits(head499.body_start_bit);
        class_id9 = static_cast<std::int16_t>(pb.ReadBL());
        ver9 = static_cast<std::uint32_t>(pb.ReadBL());
        (void)pb.ReadB();
        data_bits9 = static_cast<std::int64_t>(pb.ReadBL());
    }
    if (class_id9 < 500 || data_bits9 < 0 ||
        head499.body_start_bit + 16 + data_bits9 >
            static_cast<std::int64_t>(objects.size()) * 8) {
        diags.Error("t1096：源 499 头字段非法（class_id=" + std::to_string(class_id9) +
                    " bits=" + std::to_string(data_bits9) + " h=0x" + hex_handle(handle) + "）");
        return false;
    }
    std::string proxy_why9;
    const std::span<const std::uint8_t> no_blob9;
    auto proxy9 = objects::BuildMinimalProxyFrame(frame_span, source, target,
                                                 objects::kProxyObjectTypeCode, class_id9, ver9,
                                                 no_blob9, no_blob9, 0, &proxy_why9);
    if (!proxy9) {
        diags.Error("t1096：源 499 最小代理重发失败 h=0x" + hex_handle(handle) + "：" +
                    proxy_why9);
        return false;
    }
    diags.Info("t1096：源 499 改最小代理（h=0x" + hex_handle(handle) +
               "，class_id=" + std::to_string(class_id9) + "，ver=" + std::to_string(ver9) +
               "，" + std::to_string(proxy9->size()) + "B）");
    if (class_id_out != nullptr) *class_id_out = class_id9;
    if (version_out != nullptr) *version_out = ver9;
    return true;
}

static bool ClassNameIs(const format::ClassTable& classes, std::int16_t code,
                        const std::string& want) {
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
}

bool PrecheckCustomObjectsForR2013Target(std::span<const std::uint8_t> objects,
                                         DwgVersion source, DwgVersion target,
                                         const std::vector<PrecheckFrameRef>& order,
                                         const format::ClassTable& classes,
                                         bool proxy_experiment, bool carry_experiment,
                                         Diagnostics& diags) {

    if (target != DwgVersion::kAc1027 && target != DwgVersion::kAc1032) return true;
    for (const auto& ref : order) {
        if (ref.offset >= objects.size()) continue;
        const auto frame = std::span<const std::uint8_t>(objects).subspan(ref.offset);
        const std::int16_t t = ReadFrameTypeCode(frame, source);
        const bool arc = ClassNameIs(classes, t, "ARCALIGNEDTEXT");
        const bool tch = ClassNameIs(classes, t, "TCH_DBCONFIG");
        char hbuf[32];
        std::snprintf(hbuf, sizeof(hbuf), "0x%llX",
                      static_cast<unsigned long long>(ref.handle));

        if (arc) {
            if (!proxy_experiment && !carry_experiment) {
                diags.Error(std::string("跨版本转换：源含复杂自定义对象 h=") + hbuf +
                            " type=" + std::to_string(t) +
                            "（ARCALIGNEDTEXT）——目标 AC1027/AC1032 需按 AutoCAD "
                            "代理化（AcDbProxyEntity/ProxyObject）改写，本仓未建模；"
                            "产物会在 open/load 阶段挂起。具名拒（t1052），不产出挂起产物");
                return false;
            }
        } else if (tch) {
            diags.Info(std::string("跨版本转换：无几何配置对象原样搬 h=") + hbuf +
                       " type=" + std::to_string(t) + "（TCH_DBCONFIG）");
        }
    }
    return true;
}

bool InlineAcisPayloadsForDowngrade(std::span<const format::BuildSection> sections,
                                    std::span<const std::uint8_t> objects, DwgVersion source,
                                    DwgVersion target,
                                    const std::vector<PrecheckFrameRef>& order,
                                    objects::AcisPayloadMap* payloads_out,
                                    Diagnostics& diags) {

    bool acds_found = false;
    for (const auto& sec : sections) {
        if (sec.name != "AcDb:AcDsPrototype_1b") continue;
        acds_found = true;
        format::AcDsDataTree tree;
        if (!format::AcDsDataTree::TryParse(sec.content, tree)) {
            diags.Error("跨版本转换：AcDb:AcDsPrototype_1b 数据树解不动，无法把外置 ACIS "
                        "负载内嵌回目标帧（目标 " + std::string(VersionSignature(target)) +
                        "），整份具名拒");
            return false;
        }
        int mapped = 0;
        for (const auto& f : order) {
            if (f.handle == 0 || f.offset >= objects.size()) continue;
            const auto head = std::span<const std::uint8_t>(objects).subspan(f.offset);
            const std::int16_t tcode = ReadFrameTypeCode(head, source);
            if (tcode != 0x25 && tcode != 0x26 && tcode != 0x27) continue;
            std::vector<std::uint8_t> blob;
            if (!tree.TryGetAcisBlob(f.handle, blob)) continue;
            payloads_out->emplace(f.handle, std::move(blob));
            ++mapped;
        }
        if (mapped > 0) {
            diags.Info("跨版本转换：AcDs 外置 ACIS 负载 " + std::to_string(mapped) +
                       " 枚将按句柄内嵌回目标帧（目标 " +
                       std::string(VersionSignature(target)) + "）");
        }

        const std::size_t total = tree.CountAcisPayloads();
        if (total > payloads_out->size()) {
            diags.Error("跨版本转换：AcDs 外置 ACIS 负载 " + std::to_string(total) + " 枚仅 " +
                        std::to_string(payloads_out->size()) +
                        " 枚映射到实体帧，整份具名拒（不静默丢 3D）");
            return false;
        }
        break;
    }
    if (!acds_found) {
        diags.Info("跨版本转换：源无 AcDb:AcDsPrototype_1b 节，无外置 ACIS 负载需内嵌");
    }
    return true;
}

void TraceHandleTypeCode(std::uint64_t handle, std::int16_t raw_t,
                         const format::ClassTable& classes) {
    const char* th = std::getenv("DWG_T1090_TRACE_HANDLES");
    if (th == nullptr) return;
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%llX", static_cast<unsigned long long>(handle));
    if (std::string(th).find(buf) == std::string::npos) return;
    std::string nm;
    if (raw_t >= 500 && !classes.Empty()) nm = std::string(classes.NameOf(raw_t));
    std::fprintf(stderr, "t1090 trace h=0x%llX type=%d name=%s\n",
                 static_cast<unsigned long long>(handle), static_cast<int>(raw_t), nm.c_str());
}

std::optional<std::vector<std::uint8_t>> LoadInjectedFrame(std::uint64_t handle) {
    const char* frame_dir = std::getenv("DWG_T1077_FRAME_DIR");
    if (frame_dir == nullptr) return std::nullopt;
    char path[512];
    std::snprintf(path, sizeof(path), "%s/%llX.bin", frame_dir,
                  static_cast<unsigned long long>(handle));
    std::ifstream ff(path, std::ios::binary);
    if (!ff) return std::nullopt;
    return std::vector<std::uint8_t>{std::istreambuf_iterator<char>(ff),
                                     std::istreambuf_iterator<char>()};
}

bool TryCarryCustomObject(
    std::span<const std::uint8_t> objects, std::size_t ms_start, std::size_t src_end,
    std::int16_t raw_t, std::uint64_t handle, bool mapped, std::vector<std::uint8_t>& out,
    std::vector<std::pair<std::uint64_t, std::uint32_t>>& new_pairs, Diagnostics& diags) {
    if (src_end <= ms_start) return false;
    const auto hex_handle = [](std::uint64_t v) {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%llX", static_cast<unsigned long long>(v));
        return std::string(buf);
    };
    std::vector<std::uint8_t> carried_bytes(
        objects.begin() + static_cast<std::ptrdiff_t>(ms_start),
        objects.begin() + static_cast<std::ptrdiff_t>(src_end));
    diags.Info("跨版本转换：复杂自定义对象同族 carry（h=0x" + hex_handle(handle) +
               " type=" + std::to_string(raw_t) + "，" + std::to_string(carried_bytes.size()) +
               "B）");
    if (mapped) new_pairs.emplace_back(handle, static_cast<std::uint32_t>(out.size()));
    out.insert(out.end(), carried_bytes.begin(), carried_bytes.end());
    return true;
}

bool RebuildAndRecordProxy499(
    std::span<const std::uint8_t> objects, std::size_t ms_start, DwgVersion source,
    DwgVersion target, std::uint64_t handle, Diagnostics& diags,
    std::map<std::uint64_t, std::pair<std::int16_t, std::uint32_t>>& replace499) {
    std::int16_t class_id9 = 0;
    std::uint32_t ver9 = 0;
    std::string why499;
    if (!RebuildProxy499Frame(objects, objects.subspan(ms_start), ms_start, source, target,
                              handle, diags, &class_id9, &ver9, &why499)) {
        return false;
    }
    replace499[handle] = std::make_pair(class_id9, ver9);
    return true;
}

}
