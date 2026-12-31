#include "dwg/core/document.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <mutex>
#include <new>
#include <set>
#include <stdexcept>
#include <fstream>
#include <string>
#include <system_error>

#include "dwg/core/format/class_table.hpp"
#include "dwg/core/format/acds_data_tree.hpp"
#include "dwg/core/format/acis_sab.hpp"
#include "dwg/core/format/sat_text_geometry.hpp"
#include "dwg/core/format/container_r2000.hpp"
#include "dwg/core/format/container_r2004.hpp"
#include "dwg/core/format/container_r2007.hpp"
#include "dwg/core/format/file_header.hpp"
#include "dwg/core/format/system_probe.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/compression/chunk_locator.hpp"
#include "dwg/core/objects/handle_map.hpp"
#include "dwg/core/objects/object_rescan.hpp"
#include "dwg/core/objects/object_walker.hpp"
#include "dwg/core/objects/reader/entity_reader.hpp"
#include "dwg/core/model/entities/modeler_geometry_entity.hpp"
#include "dwg/core/model/entities/symbol_tables.hpp"
#include "dwg/core/model/table_companion_binder.hpp"

namespace dwg::core {
namespace {

void DecodeHeaderVarsInto(Document& doc, const format::Section* section,
                          Diagnostics& diags) {
    if (section == nullptr || section->Data().empty()) return;
    try {
        format::HeaderVars hv = format::DecodeHeaderVars(section->Data(), doc.Version());

        try {
            const format::HvBag bag =
                format::DecodeHeaderVarsFull(section->Data(), doc.Version());
            const auto it = bag.find("DIMSTYLE");
            if (it != bag.end())
                if (const auto* h = std::get_if<format::HvHandle>(&it->second))
                    hv.dimstyle_handle = h->value;

            doc.SetHeaderVarBag(bag);
        } catch (const io::BitStreamError& ex) {

            diags.Warn(std::string("头部变量全量解码失败；DIMSTYLE 句柄保持 0：") + ex.what());
        }
        doc.SetHeaderVars(std::move(hv));
    } catch (const io::BitStreamError& ex) {
        diags.Warn(std::string("头部变量解码失败；LTSCALE/CELTSCALE 取默认 1：") +
                   ex.what());
    }
}

void LoadUnsupported(Diagnostics& diags, DwgVersion version) {
    if (version == DwgVersion::kUnknown) {
        diags.Warn("签名不可识别；仅做结构扫描。");
        return;
    }
    diags.Error("版本 " + std::string(VersionSignature(version)) + " 低于最低支持版本 " +
                std::string(VersionSignature(kMinimumSupported)) + "；仅识别签名，拒绝解析。");
}

void DecodeFrames(Document& doc, std::span<const std::uint8_t> objects,
                  const std::vector<objects::ObjectFrame>& mapped,
                  const std::vector<objects::ObjectFrame>& rescanned, DwgVersion version,
                  const format::ClassTable* classes, Diagnostics& diags);

void LoadR2000(Document& doc, std::span<const std::uint8_t> bytes, Diagnostics& diags,
               bool& container_ok) {
    const auto container = format::ContainerR2000::TryParse(bytes, diags);
    if (!container) {
        container_ok = false;
        diags.Warn("R2000 容器解析失败；仅保留诊断与原始字节。");
        return;
    }
    doc.SetSections(container->Sections());

    if (container->ObjectMap().empty()) {
        diags.Error("R2000: HANDLES 对象映射为空/不可用；对象流不可用。");
        return;
    }

    for (const auto& s : container->Sections()) {
        if (s.Name() == "Header") {
            DecodeHeaderVarsInto(doc, &s, diags);
            break;
        }
    }

    format::ClassTable classes;
    for (const auto& s : container->Sections()) {
        if ((s.Name() != "AcDb:Classes" && s.Name() != "Classes") || s.Data().empty()) continue;
        classes = format::ClassTable::Parse(s.Data(), DwgVersion::kAc1015);
        break;
    }
    doc.SetClassTable(classes);

    const auto& map = container->ObjectMap();
    const auto walk = objects::WalkObjects(bytes, map, DwgVersion::kAc1015, diags);
    doc.SetWalkCounts(walk.stats.objects_seen, walk.stats.errors);

    DecodeFrames(doc, bytes, walk.frames, {}, DwgVersion::kAc1015, &classes, diags);
}

void LoadByChunkProbe(Document& doc, Diagnostics& diags);

void WalkAndDecode(Document& doc, std::span<const std::uint8_t> objects,
                   const std::vector<std::pair<std::uint64_t, std::uint32_t>>& map,
                   DwgVersion version, const format::ClassTable* classes, Diagnostics& diags) {
    const auto walk = objects::WalkObjects(objects, map, version, diags);

    std::set<std::uint32_t> seen;
    for (const auto& m : map) seen.insert(m.second);

    const auto rescan = objects::RescanUnmappedObjects(objects, version, seen, diags);

    doc.SetWalkCounts(walk.stats.objects_seen + rescan.objects_seen, walk.stats.errors);

    DecodeFrames(doc, objects, walk.frames, rescan.frames, version, classes, diags);
}

void DecodeFrames(Document& doc, std::span<const std::uint8_t> objects,
                  const std::vector<objects::ObjectFrame>& mapped,
                  const std::vector<objects::ObjectFrame>& rescanned, DwgVersion version,
                  const format::ClassTable* classes, Diagnostics& diags) {
    std::vector<std::unique_ptr<Entity>> entities;
    std::vector<std::unique_ptr<Entity>> markers;
    std::vector<std::unique_ptr<Entity>> companions;
    std::vector<std::unique_ptr<Entity>> tables;
    entities.reserve(mapped.size() + rescanned.size());
    const auto reader = objects::EntityReader::ForVersion(version);

    reader->AttachClassTable(classes);

    reader->SetLegacyCodepage(doc.Codepage());
    doc.ClearFrames();

    doc.SetObjectData(std::vector<std::uint8_t>(objects.begin(), objects.end()));

    auto take = [&entities, &markers, &companions, &tables](std::unique_ptr<Entity> e) {
        if (!e) return;
        if (IsStructuralMarker(e->Type())) {
            markers.push_back(std::move(e));
        } else if (IsCompanionObject(e->Type())) {
            companions.push_back(std::move(e));
        } else if (IsTableObject(e->Type())) {
            tables.push_back(std::move(e));
        } else {
            entities.push_back(std::move(e));
        }
    };

    auto land = [&doc, &take, &reader, objects, &diags](
                    const objects::ObjectFrame& frame, bool from_rescan,
                    Document::FrameOutcome forced) {
        auto outcome = reader->Decode(objects, frame, diags);
        Document::FrameOutcome kind = forced;
        std::string reason;
        if (kind == Document::FrameOutcome::kDecoded) {
            if (outcome.entity) {

            } else if (outcome.non_entity_object) {

                kind = Document::FrameOutcome::kNonEntityObject;
                reason = "非实体对象（" + outcome.non_entity_name +
                         "）：无绘制几何、不属九表，由引用方按句柄消费";
            } else {

                kind = from_rescan ? Document::FrameOutcome::kDropped
                                   : Document::FrameOutcome::kRejected;
                reason = outcome.reject_reason;
            }
        } else {
            reason = outcome.reject_reason;
        }

        if (!from_rescan) take(std::move(outcome.entity));

        if (!from_rescan && outcome.arc_aligned_capture.has_value()) {
            doc.AddArcAlignedCapture(std::move(*outcome.arc_aligned_capture));
        }

        if (!from_rescan && outcome.field_capture.has_value()) {
            doc.AddFieldCapture(std::move(*outcome.field_capture));
        }

        if (!from_rescan && outcome.mleader_context_capture.has_value()) {
            doc.AddMLeaderContextCapture(std::move(*outcome.mleader_context_capture));
        }
        doc.AddFrame(Document::FrameInfo{frame.Handle(),
                                         frame.TypeCode(),
                                         frame.BodyStart(),
                                         frame.BodyEnd() - frame.BodyStart(),
                                         from_rescan,
                                         kind,
                                         std::move(reason),
                                         outcome.eed_start_bit,
                                         outcome.eed_end_bit});
    };

    for (const auto& frame : mapped) land(frame, false, Document::FrameOutcome::kDecoded);

    std::set<std::pair<std::uint64_t, std::int16_t>> handle_seen;
    std::set<std::pair<std::uint64_t, std::int16_t>> body_seen;
    for (const auto& frame : rescanned) {
        bool duplicate = false;
        if (frame.Handle() != 0) {
            duplicate = !handle_seen.insert({frame.Handle(), frame.TypeCode()}).second;
        } else {
            const auto body_key =
                std::make_pair(static_cast<std::uint64_t>(frame.BodyStart()),
                               frame.TypeCode());
            duplicate = !body_seen.insert(body_key).second;
        }

        if (duplicate) {
            doc.AddFrame(Document::FrameInfo{frame.Handle(), frame.TypeCode(), frame.BodyStart(),
                                             frame.BodyEnd() - frame.BodyStart(), true,
                                             Document::FrameOutcome::kDropped,
                                             "补扫重复帧（同一帧体被两个起点各认一次）",
                                             -1, -1});
            continue;
        }
        land(frame, true, Document::FrameOutcome::kDecoded);
    }
    doc.SetEntities(std::move(entities));
    doc.SetStructuralMarkers(std::move(markers));
    doc.SetCompanionObjects(std::move(companions));
    doc.SetTableObjects(std::move(tables));

    for (const auto& e : doc.Entities()) doc.ObserveHandle(e ? e->HandleId() : 0);
    for (const auto& m : doc.StructuralMarkers()) doc.ObserveHandle(m ? m->HandleId() : 0);
    for (const auto& c : doc.CompanionObjects()) doc.ObserveHandle(c ? c->HandleId() : 0);
    for (const auto& t : doc.TableObjects()) doc.ObserveHandle(t ? t->HandleId() : 0);
    BindTableCompanions(doc);

    {
        std::uint64_t model_space = 0, paper_space = 0;
        for (const auto& t : doc.TableObjects()) {
            if (t == nullptr) continue;
            if (const auto* ctrl = dynamic_cast<const SymbolTableControlObject*>(t.get());
                ctrl != nullptr && ctrl->Kind() == SymbolTableKind::kBlock &&
                ctrl->ExtraRefs().size() >= 2) {
                model_space = ctrl->ExtraRefs()[0];
                paper_space = ctrl->ExtraRefs()[1];
                break;
            }
        }
        auto backfill = [model_space, paper_space](Entity& e) {
            if (e.OwnerHandle() != 0) return;
            const std::uint8_t mode = e.Properties().EntMode();
            if (mode == 2 && model_space != 0)
                e.SetOwnerHandle(model_space);
            else if (mode == 1 && paper_space != 0)
                e.SetOwnerHandle(paper_space);
        };
        for (const auto& e : doc.Entities()) if (e) backfill(*e);
        for (const auto& e : doc.TableObjects()) if (e) backfill(*e);
        for (const auto& e : doc.StructuralMarkers()) if (e) backfill(*e);
    }

    doc.SyncDecodedFromFrames();
}

void LoadR2007(Document& doc, Diagnostics& diags, bool& container_ok) {
    const auto container = format::ContainerR2007::TryParse(doc.RawBytes(), diags);
    if (!container) {
        container_ok = false;
        diags.Info("AC1021 容器解析失败；退回压缩块探测。");
        LoadByChunkProbe(doc, diags);
        return;
    }

    std::vector<format::Section> sections;
    sections.reserve(container->Sections().size());
    for (const auto& s : container->Sections()) {
        format::Section sec(s.name, 0,
                            static_cast<std::uint32_t>(std::max<std::int64_t>(s.data_size, 0)),
                            static_cast<std::uint32_t>(std::max<std::int64_t>(s.data_size, 0)),
                            true);
        if (s.name == "AcDb:SummaryInfo") {
            if (auto summary = container->ReadSection(doc.RawBytes(), "AcDb:SummaryInfo", diags);
                summary.has_value()) {
                sec.SetData(summary->Data());
            }
        }
        sections.push_back(std::move(sec));
    }
    doc.SetSections(std::move(sections));

    const std::size_t section_count =
        container->Header().num_sections > 0
            ? static_cast<std::size_t>(container->Header().num_sections - 1)
            : std::size_t{0};
    diags.Info("R2004+ container loaded: " + std::to_string(section_count) + " sections");

    if (const auto hs = container->ReadSection(doc.RawBytes(), "AcDb:Header", diags)) {
        if (!hs->Data().empty())
            diags.Info("Header section: " + std::to_string(hs->Data().size()) + " bytes");
        DecodeHeaderVarsInto(doc, &*hs, diags);
    }

    const auto objects = container->ReadSection(doc.RawBytes(), "AcDb:AcDbObjects", diags);
    const auto handles = container->ReadSection(doc.RawBytes(), "AcDb:Handles", diags);
    if (!objects || objects->Data().empty() || !handles || handles->Data().empty()) {
        diags.Error("AC1021: 对象流或句柄节解不出来；走查跳过。");
        return;
    }

    format::ClassTable classes;
    if (const auto classes_section = container->ReadSection(doc.RawBytes(), "AcDb:Classes", diags);
        classes_section && !classes_section->Data().empty()) {
        classes = format::ClassTable::Parse(classes_section->Data(), DwgVersion::kAc1021);
    }
    doc.SetClassTable(classes);

    const auto& obj_data = objects->Data();
    const auto map_raw = objects::ParseHandleOffsets(handles->Data(), diags);
    std::vector<std::pair<std::uint64_t, std::uint32_t>> map;
    map.reserve(map_raw.size());

    std::size_t dropped = 0;
    std::uint64_t first_dropped = 0;
    for (const auto& m : map_raw) {

        if (m.offset != 0 && static_cast<std::uint64_t>(m.offset) + 2 < obj_data.size()) {
            map.emplace_back(m.handle, m.offset);
        } else if (m.offset != 0) {
            if (dropped == 0) first_dropped = m.handle;
            ++dropped;
        }
    }
    if (dropped > 0) {
        diags.Warn("AC1021: 句柄映射有 " + std::to_string(dropped) + "/" +
                   std::to_string(map_raw.size()) + " 条偏移越出对象节（首条句柄=" +
                   std::to_string(first_dropped) + "），已丢弃");
    }
    if (map.empty()) {
        diags.Error("AC1021: 句柄映射为空/对象流不可用。");
        return;
    }

    WalkAndDecode(doc, obj_data, map, DwgVersion::kAc1021, &classes, diags);
}

void LoadByChunkProbe(Document& doc, Diagnostics& diags) {
    const auto chunks = compression::FindSystemChunks(doc.RawBytes());
    std::vector<format::Section> sections;
    sections.reserve(chunks.size() + 1);
    int idx = 1;
    for (const auto& c : chunks) {

        std::string name = "chunk" + std::to_string(idx++);
        std::size_t best = 0;
        const std::string_view text(reinterpret_cast<const char*>(c.decoded.data()),
                                    std::min<std::size_t>(c.decoded.size(), 64 * 1024));
        for (const std::string_view candidate :
             {"AcDb:Header", "AcDb:Classes", "AcDb:Handles", "AcDb:AcDbObjects",
              "AcDb:Preview", "AcDb:AppInfo"}) {
            if (text.find(candidate) != std::string_view::npos && candidate.size() > best) {
                best = candidate.size();
                name = std::string(candidate);
            }
        }
        format::Section s(name, static_cast<std::int64_t>(c.offset), 0,
                          static_cast<std::uint32_t>(c.decoded.size()), true);
        s.SetData(c.decoded);
        sections.push_back(std::move(s));
        diags.Info("探测到压缩块 @0x" + std::to_string(c.offset) + " 命中标记=" +
                   std::to_string(c.matched_names) + " 解码=" +
                   std::to_string(c.decoded.size()) + "B");
    }
    if (sections.empty()) {

        format::Section s("(scan)", 0, static_cast<std::uint32_t>(doc.RawBytes().size()),
                          static_cast<std::uint32_t>(doc.RawBytes().size()), false);
        s.SetData(std::vector<std::uint8_t>(doc.RawBytes().begin(), doc.RawBytes().end()));
        sections.push_back(std::move(s));
        diags.Warn("未探测到任何压缩块；整文件登记为 (scan) 节。");
    }
    doc.SetSections(std::move(sections));
}

class AcisAttachVisitor final : public MutableEntityVisitor {
public:
    explicit AcisAttachVisitor(const format::AcDsDataTree& tree) noexcept : tree_(tree) {}

    void Visit(ModelerGeometryEntity& v) override {
        if (v.AcisData().has_value()) return;
        std::vector<std::uint8_t> blob;
        if (!tree_.TryGetAcisBlob(v.HandleId(), blob)) return;
        v.SetAcisData(std::move(blob));

        std::vector<Vec3> vertices;
        const auto& data = v.AcisData().value();
        const std::string text(reinterpret_cast<const char*>(data.data()), data.size());
        bool sab_wcs = false;
        if (format::AcisSab::TryReadVertices(data, vertices, &sab_wcs)) {
            v.SetAcisVertices(std::move(vertices));
            v.SetAcisVerticesWcs(sab_wcs);
        } else if (format::SatTextGeometry::TryReadVerticesTransformed(text, vertices)) {
            v.SetAcisVertices(std::move(vertices));
            v.SetAcisVerticesWcs(true);
        }
        ++attached_;
    }

    std::size_t attached() const noexcept { return attached_; }

private:
    const format::AcDsDataTree& tree_;
    std::size_t attached_ = 0;
};

void LoadR2004(Document& doc, DwgVersion version, Diagnostics& diags, bool& container_ok) {
    const auto container = format::ContainerR2004::TryParse(doc.RawBytes(), version, diags);
    if (!container) {
        container_ok = false;

        diags.Info(std::string(VersionSignature(version)) +
                   " 容器解析失败；尝试系统区页表兜底。");
        auto probed = format::ProbeSectionsFromSystemArea(doc.RawBytes(),
                                                          static_cast<std::uint32_t>(
                                                              doc.SystemAreaAddress()),
                                                          diags);
        if (!probed.empty()) {
            doc.SetSections(std::move(probed));
            diags.Info("容器失败但系统区页表可用；节清单来自兜底路径。");
            return;
        }
        diags.Info("系统区页表也不可用；退回压缩块探测。");
        LoadByChunkProbe(doc, diags);
        return;
    }
    doc.SetSections(container->Sections());

    diags.Info("R2004+ container loaded: " +
               std::to_string(container->Header().section_array_size) + " sections");

    const format::Section* header = container->FindSection("AcDb:Header");
    if (header != nullptr && !header->Data().empty())
        diags.Info("Header section: " + std::to_string(header->Data().size()) + " bytes");
    DecodeHeaderVarsInto(doc, header, diags);

    const auto* objects_section = container->FindSection("AcDb:AcDbObjects");
    if (objects_section == nullptr || objects_section->Data().empty()) {
        diags.Error("未找到 AcDb:AcDbObjects 节或该节为空；对象流不可用。");
        return;
    }
    const auto* handles_section = container->FindSection("AcDb:Handles");
    if (handles_section == nullptr || handles_section->Data().empty()) {
        diags.Error("未找到 AcDb:Handles 节；无法定位对象，走查跳过。");
        return;
    }

    format::ClassTable classes;
    if (const auto* classes_section = container->FindSection("AcDb:Classes");
        classes_section != nullptr && !classes_section->Data().empty()) {
        classes = format::ClassTable::Parse(classes_section->Data(), version);
    }
    doc.SetClassTable(classes);

    const auto& objects = objects_section->Data();
    const auto map_raw = objects::ParseHandleOffsets(handles_section->Data(), diags);

    std::vector<std::pair<std::uint64_t, std::uint32_t>> map;
    map.reserve(map_raw.size());

    std::size_t dropped = 0;
    std::uint64_t first_dropped = 0;
    for (const auto& m : map_raw) {

        if (m.offset != 0 &&
            static_cast<std::uint64_t>(m.offset) + 2 < objects.size()) {
            map.emplace_back(m.handle, m.offset);
        } else if (m.offset != 0) {
            if (dropped == 0) first_dropped = m.handle;
            ++dropped;
        }
    }
    if (dropped > 0) {
        diags.Warn("R2004+: 句柄映射有 " + std::to_string(dropped) + "/" +
                   std::to_string(map_raw.size()) + " 条偏移越出对象节（首条句柄=" +
                   std::to_string(first_dropped) + "），已丢弃");
    }

    if (map.empty()) {
        diags.Error("R2004+: 句柄映射为空；对象流不可用。");
        return;
    }
    WalkAndDecode(doc, objects, map, version, &classes, diags);

    if (version >= DwgVersion::kAc1027) {
        if (const auto* acds_section = container->FindSection("AcDb:AcDsPrototype_1b");
            acds_section != nullptr && !acds_section->Data().empty()) {
            format::AcDsDataTree tree;
            if (format::AcDsDataTree::TryParse(acds_section->Data(), tree)) {
                AcisAttachVisitor attach(tree);
                for (const auto& e : doc.Entities()) e->Accept(attach);
                if (attach.attached() > 0) {
                    diags.Info("AcDs 数据树按句柄挂回 ACIS 负载 " +
                               std::to_string(attach.attached()) + " 枚。");
                }
            }
        }
    }
}

std::string LowerAscii(std::string text) {
    for (char& c : text) {
        const auto u = static_cast<unsigned char>(c);
        if (u >= 'A' && u <= 'Z') c = static_cast<char>(u - 'A' + 'a');
    }
    return text;
}

std::string NormalizeSlashes(std::string text) {
    for (char& c : text)
        if (c == '\\') c = '/';
    return text;
}

std::string EnvOrEmpty(const char* key) {
    const char* value = std::getenv(key);
    return value == nullptr ? std::string() : std::string(value);
}

bool HasPathSegment(const std::string& lowered, const std::string& segment_lowered) {
    std::size_t start = 0;
    while (true) {
        const std::size_t slash = lowered.find('/', start);
        const std::size_t stop = slash == std::string::npos ? lowered.size() : slash;
        if (stop - start == segment_lowered.size() &&
            lowered.compare(start, segment_lowered.size(), segment_lowered) == 0)
            return true;
        if (slash == std::string::npos) return false;
        start = slash + 1;
    }
}

bool UnderPrefix(const std::string& lowered_path, const std::string& lowered_prefix) {
    if (lowered_prefix.empty() || lowered_path.size() < lowered_prefix.size()) return false;
    if (lowered_path.compare(0, lowered_prefix.size(), lowered_prefix) != 0) return false;
    return lowered_path.size() == lowered_prefix.size() || lowered_path[lowered_prefix.size()] == '/';
}

std::string TrimTrailingSlash(std::string text) {
    while (!text.empty() && text.back() == '/') text.pop_back();
    return text;
}

struct CorpusReadLogState {
    bool enabled = false;
    std::string tag;
    std::string temp_prefix;
    std::ofstream stream;
    std::mutex mutex;
};

bool IsCorpusDrawingPath(const CorpusReadLogState& state, const std::string& path) {
    const std::string lowered = LowerAscii(NormalizeSlashes(path));
    if (lowered.size() < 4 || lowered.compare(lowered.size() - 4, 4, ".dwg") != 0) return false;
    if (HasPathSegment(lowered, "out")) return false;
    if (!state.temp_prefix.empty() && UnderPrefix(lowered, state.temp_prefix)) return false;
    if (HasPathSegment(lowered, "fixtures")) return true;
    if (HasPathSegment(lowered, "新增图纸") || HasPathSegment(lowered, "最简各版本图纸")) return true;
    for (const char* key : {"DWG_CORPUS_ROOT", "SISTER_CSHARP_REPO"}) {
        const std::string root =
            TrimTrailingSlash(LowerAscii(NormalizeSlashes(EnvOrEmpty(key))));
        if (UnderPrefix(lowered, root)) return true;
    }
    return false;
}

std::string JsonEscape(const std::string& text) {
    std::string out;
    out.reserve(text.size() + 8);
    for (char c : text) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buf[8] = {};
                    std::snprintf(buf, sizeof buf, "\\u%04x",
                                  static_cast<unsigned>(static_cast<unsigned char>(c)));
                    out += buf;
                } else {
                    out.push_back(c);
                }
        }
    }
    return out;
}

void InitCorpusReadLog(CorpusReadLogState& state) {
    try {
        const std::string dir = EnvOrEmpty("DWG_CORPUS_READ_LOG");
        if (dir.empty()) return;
        state.tag = EnvOrEmpty("DWG_CORPUS_READ_LOG_TAG");
        std::string safe;
        for (char c : state.tag) {
            const auto u = static_cast<unsigned char>(c);
            const bool plain = (u >= '0' && u <= '9') || (u >= 'A' && u <= 'Z') ||
                               (u >= 'a' && u <= 'z') || c == '-' || c == '_' || c == '.';
            safe.push_back(plain ? c : '_');
        }
        if (safe.empty()) safe = "untagged";
        std::error_code ec;
        const std::filesystem::path base(dir);
        std::filesystem::create_directories(base, ec);
        const auto stamp = std::chrono::duration_cast<std::chrono::microseconds>(
                               std::chrono::system_clock::now().time_since_epoch())
                               .count();
        for (int attempt = 0; attempt < 100 && !state.enabled; ++attempt) {
            const std::string suffix =
                attempt == 0 ? std::string() : "-" + std::to_string(attempt);
            const std::filesystem::path candidate =
                base / (safe + "-" + std::to_string(stamp) + suffix + ".jsonl");
            if (std::filesystem::exists(candidate, ec)) continue;
            std::ofstream out(candidate, std::ios::app);
            if (!out) continue;
            state.stream = std::move(out);
            state.enabled = true;
        }
        const std::filesystem::path temp = std::filesystem::temp_directory_path(ec);
        if (!ec && !temp.empty())
            state.temp_prefix =
                TrimTrailingSlash(LowerAscii(NormalizeSlashes(temp.generic_string())));
    } catch (...) {
        state.enabled = false;
    }
}

CorpusReadLogState& CorpusReadLog() {
    static CorpusReadLogState state;
    static const bool initialized = (InitCorpusReadLog(state), true);
    (void)initialized;
    return state;
}

void RecordCorpusRead(const std::filesystem::path& path, std::size_t bytes) {
    try {
        auto& state = CorpusReadLog();
        if (!state.enabled) return;
        const auto u8 = path.u8string();
        const std::string text(reinterpret_cast<const char*>(u8.data()), u8.size());
        if (!IsCorpusDrawingPath(state, text)) return;
        const auto ts = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::system_clock::now().time_since_epoch())
                            .count();
        std::lock_guard<std::mutex> guard(state.mutex);
        state.stream << "{\"tag\":\"" << JsonEscape(state.tag) << "\",\"path\":\""
                     << JsonEscape(text) << "\",\"bytes\":" << bytes << ",\"ts\":" << ts
                     << "}\n";
        state.stream.flush();
    } catch (...) {

    }
}

}

Document Document::LoadFromBytes(std::string name, std::vector<std::uint8_t> bytes) {
    Document doc;
    doc.name_ = std::move(name);
    doc.bytes_ = std::move(bytes);
    auto& diags = doc.diagnostics_;

    if (doc.bytes_.size() < 6) {

        diags.Error("文件不足 6 字节，连版本签名都放不下");
        return doc;
    }

    const auto header = format::FileHeader(doc.bytes_);
    doc.version_ = header.Version();
    doc.SetLoaded(std::string(header.VersionString()), header.CodepageGuess(),
                  header.PreviewAddress(), header.SystemAreaAddress());

    if (!dwg::core::IsSupportedVersion(doc.version_)) {
        LoadUnsupported(diags, doc.version_);
        return doc;
    }

    bool container_ok = true;
    try {
        if (IsR2000(doc.version_)) {
            LoadR2000(doc, doc.bytes_, diags, container_ok);
        } else if (doc.version_ == DwgVersion::kAc1021) {

            LoadR2007(doc, diags, container_ok);
        } else if (IsR2004Plus(doc.version_)) {
            LoadR2004(doc, doc.version_, diags, container_ok);
        } else {
            diags.Warn("版本档位无对应容器实现");
        }
    } catch (const std::bad_alloc&) {
        diags.Error("读图中止：内存分配失败（bad_alloc，坏文件诱导超大申请）；已保留部分读入结果。");
    } catch (const std::length_error&) {
        diags.Error("读图中止：长度越界（length_error，坏文件诱导超大申请）；已保留部分读入结果。");
    }

    const auto& secs = doc.Sections();
    if (!container_ok) {
        if (secs.size() == 1 && secs.front().Name() == "(scan)" &&
            doc.ObjectsSeen() == 0) {
            diags.Error("容器解析失败：节清单兜底为整文件 (scan) 扫描节且走查 0 对象"
                        "（文件截断或容器残破）；拒绝按空图放行。");
        } else {
            diags.Error("容器解析失败：主容器未能解析（当前节清单来自兜底探测或为空，未走查对象）；"
                        "拒绝按空图放行。");
        }
    }
    return doc;
}

Document Document::Load(const std::filesystem::path& path) {

    std::ifstream in(path, std::ios::binary);
    if (!in) {
        Document doc;

        const auto u8 = path.u8string();
        doc.name_ = std::string(u8.begin(), u8.end());
        doc.diagnostics_.Error("文件不存在或不可读: " + doc.name_);
        return doc;
    }
    in.seekg(0, std::ios::end);
    const auto end = in.tellg();
    std::vector<std::uint8_t> bytes;
    if (end >= 0) {
        in.seekg(0, std::ios::beg);
        bytes.resize(static_cast<std::size_t>(end));
        if (end > 0)
            in.read(reinterpret_cast<char*>(bytes.data()),
                    static_cast<std::streamsize>(end));
    } else {

        in.clear();
        char buf[65536];
        while (in.read(buf, sizeof buf) || in.gcount() > 0)
            bytes.insert(bytes.end(), buf, buf + static_cast<std::size_t>(in.gcount()));
    }
    const auto u8 = path.u8string();

    RecordCorpusRead(path, bytes.size());
    return LoadFromBytes(std::string(u8.begin(), u8.end()), std::move(bytes));
}

Document Document::Load(const std::string& path) {

    std::filesystem::path wide;
    try {
        const std::u8string u8(reinterpret_cast<const char8_t*>(path.data()), path.size());
        wide = std::filesystem::path(u8);
    } catch (...) {
        wide = std::filesystem::path(path);
    }
    return Load(wide);
}

Entity* Document::FindEntity(EntityHandle handle) noexcept {
    for (auto& e : entities_)
        if (e && e->HandleId() == handle) return e.get();
    return nullptr;
}

const Entity* Document::FindEntity(EntityHandle handle) const noexcept {
    for (const auto& e : entities_)
        if (e && e->HandleId() == handle) return e.get();
    return nullptr;
}

Box3 Document::ComputeExtents() const {
    Box3 box;
    for (const auto& e : entities_)
        if (e) box.Add(e->Bounds());
    return box;
}

void Document::SyncDecodedFromFrames() noexcept {
    int decoded = 0;
    for (const auto& frame : frames_) {
        if (frame.outcome == FrameOutcome::kDecoded) ++decoded;
    }
    objects_decoded_ = decoded;
}

}

namespace dwg::core {

std::string_view FrameOutcomeName(Document::FrameOutcome outcome) noexcept {
    switch (outcome) {
        case Document::FrameOutcome::kDecoded: return "decoded";

        case Document::FrameOutcome::kNonEntityObject: return "non-entity";
        case Document::FrameOutcome::kRejected: return "rejected";
        case Document::FrameOutcome::kDropped: return "dropped";
    }
    return "rejected";
}

}
