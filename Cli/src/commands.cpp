#include "commands.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdint>
#include <fstream>
#include <cmath>
#include <filesystem>
#include <map>
#include <set>
#include <string_view>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <utility>
#include <vector>

#include "dwg/api/database.hpp"
#include "dwg/api/svg_export.hpp"
#include "dwg/api/world_frame.hpp"
#include "dwg/core/io/atomic_write.hpp"

#include "dwg/core/space_partition.hpp"
#include "text_encoding.hpp"
#include "dwg/api/version.hpp"

namespace dwg_cli {
namespace {

std::string OneLine(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (const char c : s) {
        const unsigned char u = static_cast<unsigned char>(c);
        out.push_back(u < 0x20 || u == 0x7F ? ' ' : c);
    }
    return out;
}

std::string SanitizeUtf8(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) { out.push_back(s[i++]); continue; }
        std::size_t len = 0;
        std::uint32_t cp = 0;
        if (c >= 0xC2 && c <= 0xDF) { len = 2; cp = c & 0x1FU; }
        else if (c >= 0xE0 && c <= 0xEF) { len = 3; cp = c & 0x0FU; }
        else if (c >= 0xF0 && c <= 0xF4) { len = 4; cp = c & 0x07U; }
        else { out += "\xEF\xBF\xBD"; ++i; continue; }
        bool ok = i + len <= s.size();
        for (std::size_t k = 1; ok && k < len; ++k) {
            const unsigned char cc = static_cast<unsigned char>(s[i + k]);
            if ((cc & 0xC0U) != 0x80U) { ok = false; break; }
            cp = (cp << 6) | (cc & 0x3FU);
        }
        const bool surrogate = len == 3 && cp >= 0xD800U && cp <= 0xDFFFU;
        const bool overlong = (len == 2 && cp < 0x80U) || (len == 3 && cp < 0x800U) ||
                              (len == 4 && cp < 0x10000U);
        if (!ok || surrogate || overlong || cp > 0x10FFFFU) {
            out += "\xEF\xBF\xBD";
            ++i;
            continue;
        }
        out.append(s.substr(i, len));
        i += len;
    }
    return out;
}

std::unique_ptr<dwg::api::Database> OpenDrawing(const std::string& path) {
    std::unique_ptr<dwg::api::Database> db;
    const auto rc = dwg::api::Database::TryOpen(path, db);

    if (rc == dwg::api::Result::kOk) return db;
    std::cerr << "LOAD_FAIL " << path << ' ' << dwg::api::ResultName(rc) << '\n';
    return nullptr;
}

}

std::string JsonNumber(double v) {
    if (!std::isfinite(v)) return "null";
    std::ostringstream os;

    os << std::setprecision(17) << v;
    return os.str();
}

std::string JsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    const std::string clean = SanitizeUtf8(s);
    for (const char c : clean) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {

                    out += "\\u00";
                    constexpr char kHex[] = "0123456789abcdef";
                    out += kHex[(c >> 4) & 0xF];
                    out += kHex[c & 0xF];
                } else {
                    out += c;
                }
                break;
        }
    }
    return out;
}

void PrintInfoOf(const dwg::api::Database& db) {
    std::cout << "文件: " << db.FilePath() << '\n';
    std::cout << "========================================================================\n";
    std::cout << "版本签名 : " << dwg::api::ToSignatureString(db.Version()) << "  ("
              << db.VersionName() << ")\n";
    std::cout << "文件大小 : " << db.FileSize() << " 字节\n";
    std::cout << '\n';

    const auto& sections = db.Sections();
    std::cout << "发现节数量: " << sections.size() << '\n';
    for (const auto& s : sections) {
        std::cout << "  " << s.name << ": comp=" << s.compressed_size
                  << " decomp=" << s.decompressed_size << (s.is_compressed ? " [lz]" : "") << '\n';
    }

    std::cout << '\n';
    std::cout << "对象走查: 总数=" << db.ObjectsSeen() << " 已解码=" << db.ObjectsDecoded()
              << " 错误=" << db.ObjectErrors() << " 实体=" << db.EntityCount() << '\n';

    std::size_t decoded = 0, non_entity = 0, rejected = 0, dropped = 0;
    for (const auto& f : db.Frames()) {
        if (f.outcome == "decoded") {
            ++decoded;
        } else if (f.outcome == "non-entity") {
            ++non_entity;
        } else if (f.outcome == "rejected") {
            ++rejected;
        } else {
            ++dropped;
        }
    }
    std::cout << dwg::api::FormatParseRate(db.ObjectsSeen(), decoded, non_entity, rejected,
                                           dropped);
}

int RunInfo(const Invocation& inv) {
    const auto db = OpenDrawing(inv.input);
    if (db == nullptr) return kExitFailure;
    PrintInfoOf(*db);

    if (db->DiagnosticSummary().errors != 0) return kExitFailure;
    return kExitSuccess;
}

namespace {

dwg::core::SpacePartitionInput MakeSpacePartitionInput(const dwg::api::Database& db) {
    dwg::core::SpacePartitionInput in;
    const auto& tables = db.TableObjects();
    in.block_headers.reserve(tables.size());
    for (const auto& t : tables)
        if (t.kind == "BlockHeader") in.block_headers.push_back({t.handle, t.name});
    const auto& entities = db.Entities();
    in.entities.reserve(entities.size());
    for (const auto& e : entities) in.entities.push_back({e.handle, e.owner_handle});
    return in;
}

constexpr std::string_view kSpaceSummaryNote =
    "AutoCAD ssget \"_X\" 口径 = 空间可选实体；本仓 实体= 含块定义内与子实体，"
    "故二者不可直接比较（ACDB_ENTITY_TOTAL = SPACE_ALL + BLOCK_INTERNAL + SUBENTITY）";

int PrintSpaceSummaryOf(const dwg::api::Database& db) {
    const dwg::core::SpacePartitionResult p = dwg::core::PartitionSpace(MakeSpacePartitionInput(db));
    const std::size_t classified = p.space_all + p.block_internal + p.subentity;
    const std::size_t entity_total = db.EntityCount();
    const std::size_t snapshots = db.Entities().size();
    if (dwg::core::IsFailure(p.error)) {
        std::cerr << "SPACE_SUMMARY_FAIL " << db.FilePath() << " 有 "
                  << p.unclassified_handles.size()
                  << " 枚实体无法归类（owner 既非块头也非实体记录；owner=0 即无 owner 指针）——"
                     "按令不并入任何一类，本面不出锚行：\n";
        for (const auto& u : p.unclassified_handles)
            std::cerr << "  h=" << std::hex << u.handle << " owner=" << u.owner_handle
                      << std::dec << '\n';
        return kExitFailure;
    }

    if (classified != entity_total || snapshots != entity_total) {
        std::cerr << "SPACE_SUMMARY_FAIL " << db.FilePath() << " 三类之和 " << classified
                  << " != ACDB_ENTITY_TOTAL " << entity_total << "（实体快照 " << snapshots
                  << " 枚）\n";
        return kExitFailure;
    }
    std::cout << "SPACE_ALL:" << p.space_all << '\n';
    std::cout << "BLOCK_INTERNAL:" << p.block_internal << '\n';
    std::cout << "SUBENTITY:" << p.subentity << '\n';
    std::cout << "ACDB_ENTITY_TOTAL:" << entity_total << '\n';
    std::cout << "SPACE_SUMMARY_NOTE:" << kSpaceSummaryNote << '\n';

    std::cout << "SPACE_SUMMARY_SPLIT:model=" << p.space_model << " paper=" << p.space_paper
              << " block_headers=" << p.block_headers << '\n';

    std::set<std::uint64_t> seen_headers;
    std::size_t block_headers_nonspace = 0;
    for (const auto& t : db.TableObjects()) {
        if (t.kind != "BlockHeader") continue;
        if (!seen_headers.insert(t.handle).second) continue;
        if (!dwg::core::IsModelSpaceName(t.name) && !dwg::core::IsPaperSpaceName(t.name))
            ++block_headers_nonspace;
    }
    std::cout << "BLOCK_HEADERS_NONSPACE:" << block_headers_nonspace << '\n';
    return kExitSuccess;
}

}

int RunSpaceSummary(const Invocation& inv) {
    const auto db = OpenDrawing(inv.input);
    if (db == nullptr) return kExitFailure;
    return PrintSpaceSummaryOf(*db);
}

int RunInfoWithSpaceSummary(const Invocation& inv) {
    const auto db = OpenDrawing(inv.input);
    if (db == nullptr) return kExitFailure;
    PrintInfoOf(*db);
    return PrintSpaceSummaryOf(*db);
}

int RunEntities(const Invocation& inv) {
    const auto db = OpenDrawing(inv.input);
    if (db == nullptr) return kExitFailure;
    PrintEntitiesOf(*db);
    return kExitSuccess;
}

void PrintEntitiesOf(const dwg::api::Database& db) {
    std::cout << "实体数: " << db.EntityCount() << '\n';

    constexpr std::size_t kCap = 80;
    const auto& entities = db.Entities();
    const std::size_t listed = entities.size() < kCap ? entities.size() : kCap;
    for (std::size_t i = 0; i < listed; ++i) {
        const auto& e = entities[i];
        std::cout << "  hdl=" << std::hex << std::setw(6) << std::setfill('0')
                  << e.handle << std::dec << std::setfill(' ') << ' ' << std::setw(10) << std::left
                  << e.type << std::right << " color=" << e.color_index;
        if (e.type == "Line") {
            std::cout << " (" << e.start.x << ',' << e.start.y << ") -> (" << e.end.x << ','
                      << e.end.y << ')';
        } else if (e.type == "Circle" || e.type == "Arc") {
            std::cout << " center=(" << e.center.x << ',' << e.center.y << ") r=" << e.radius;
        } else if (e.type == "Point") {
            std::cout << " (" << e.center.x << ',' << e.center.y << ')';
        } else if (e.type == "Shape") {

            std::cout << " shape_id=" << e.shape_id << " size=" << e.height;
        }
        std::cout << '\n';
    }
    if (entities.size() > kCap)
        std::cout << "  （实体）当前 " << kCap << " 条 / 共 " << entities.size()
                  << " 条（全部清单 --json）。\n";
}

int RunObjects(const Invocation& inv) {
    const auto db = OpenDrawing(inv.input);
    if (db == nullptr) return kExitFailure;

    for (const auto& f : db->Frames()) {
        std::cout << "h=" << std::hex << std::setw(5) << std::setfill('0')
                  << f.handle << std::dec << std::setfill(' ') << " t=" << std::setw(4)
                  << f.type_code << " bytes=" << std::setw(6) << f.size_bytes << " src="
                  << (f.from_rescan ? "rescan" : "map") << " state=" << f.outcome;

        if (!f.reason.empty()) std::cout << " why=" << OneLine(f.reason);
        std::cout << '\n';
    }
    return kExitSuccess;
}

int RunJson(const Invocation& inv) {
    const auto out_path = inv.Value("--json");
    if (!out_path || out_path->empty()) {
        std::cerr << "错误: --json 缺输出路径\n";
        return kExitUsage;
    }
    const auto db = OpenDrawing(inv.input);
    if (db == nullptr) return kExitFailure;
    if (!WriteJsonFile(*db, *out_path)) return kExitFailure;
    std::cout << "JSON 已输出: " << *out_path << '\n';
    return kExitSuccess;
}

bool WriteJsonFile(const dwg::api::Database& db, const std::string& path) {

    const auto hex = [](std::uint64_t h) {
        std::ostringstream hs;
        hs << std::hex << std::nouppercase << h;
        return hs.str();
    };
    const auto& tables = db.TableObjects();
    std::uint64_t model_space_handle = 0;
    std::uint64_t paper_space_handle = 0;
    for (const auto& t : tables) {
        if (t.kind != "BlockControl") continue;
        if (t.extra_refs.size() >= 2) {
            model_space_handle = t.extra_refs[0];
            paper_space_handle = t.extra_refs[1];
        }
        break;
    }

    const std::string version_signature = dwg::api::ToSignatureString(db.Version());

    const bool vport_values_axis = version_signature >= "AC1021";

    std::ostringstream os;
    os << "{\n";

    os << "  \"schema\": \"dwgjson-cpp/2\",\n";
    os << "  \"source\": \"" << JsonEscape(db.FilePath()) << "\",\n";

    os << "  \"file\": \"" << JsonEscape(db.FilePath()) << "\",\n";
    os << "  \"version\": \"" << version_signature << "\",\n";
    os << "  \"versionName\": \"" << JsonEscape(db.VersionName()) << "\",\n";
    os << "  \"fileSize\": " << db.FileSize() << ",\n";
    os << "  \"objectsSeen\": " << db.ObjectsSeen() << ",\n";
    os << "  \"objectsDecoded\": " << db.ObjectsDecoded() << ",\n";
    os << "  \"objectErrors\": " << db.ObjectErrors() << ",\n";
    os << "  \"walkErrors\": " << db.ObjectErrors() << ",\n";
    os << "  \"modelSpaceHandle\": \"" << hex(model_space_handle) << "\",\n";
    os << "  \"paperSpaceHandle\": \"" << hex(paper_space_handle) << "\",\n";

    os << "  \"sections\": [\n";
    const auto& sections = db.Sections();
    for (std::size_t i = 0; i < sections.size(); ++i) {
        const auto& s = sections[i];
        os << "    {\"name\": \"" << JsonEscape(s.name) << "\", \"compressed\": "
           << s.compressed_size << ", \"decompressed\": " << s.decompressed_size
           << ", \"isCompressed\": " << (s.is_compressed ? "true" : "false") << '}'
           << (i + 1 < sections.size() ? "," : "") << '\n';
    }
    os << "  ],\n";

    os << dwg_cli::BuildTypeCountsJson(db);

    os << "  \"entities\": [\n";

    WriteEntitiesJson(os, db.Entities());

    WriteArcAlignedEntitiesJson(os, db.ArcAlignedCaptures(), !db.Entities().empty());
    os << "  ],\n";

    {
        const dwg::api::WorldFrame wf = dwg::api::ComputeWorldFrame(db);
        if (wf.valid) {
            os << "  \"worldFrame\": {\"valid\": true, \"minx\": " << JsonNumber(wf.min_x)
               << ", \"miny\": " << JsonNumber(wf.min_y) << ", \"maxx\": " << JsonNumber(wf.max_x)
               << ", \"maxy\": " << JsonNumber(wf.max_y) << "},\n";
        } else {
            os << "  \"worldFrame\": {\"valid\": false},\n";
        }
    }

    {
        std::vector<const dwg::api::TableObjectInfo*> layers;
        std::vector<const dwg::api::TableObjectInfo*> blocks;
        std::vector<const dwg::api::TableObjectInfo*> vports;
        std::vector<const dwg::api::TableStyleInfo*> table_styles;
        for (const auto& ts : db.TableStyles()) {
            if (ts.captured || ts.values_committed) table_styles.push_back(&ts);
        }
        for (const auto& t : tables) {
            if (t.kind == "Layer" && !t.name.empty()) layers.push_back(&t);
            else if (t.kind == "BlockHeader") blocks.push_back(&t);

            else if (t.kind == "Vport" && t.closed) vports.push_back(&t);
        }
        const auto by_handle = [](const dwg::api::TableObjectInfo* a,
                                  const dwg::api::TableObjectInfo* b) {
            return a->handle < b->handle;
        };
        std::sort(layers.begin(), layers.end(), by_handle);
        std::sort(blocks.begin(), blocks.end(), by_handle);
        std::sort(vports.begin(), vports.end(), by_handle);
        std::sort(table_styles.begin(), table_styles.end(),
                  [](const dwg::api::TableStyleInfo* a,
                     const dwg::api::TableStyleInfo* b) { return a->handle < b->handle; });

        os << "  \"layers\": {\n";
        for (std::size_t i = 0; i < layers.size(); ++i) {
            const auto& l = *layers[i];
            os << "    \"" << hex(l.handle) << "\": {\"name\": \"" << JsonEscape(l.name) << '"';
            if (l.has_color) os << ", \"color\": " << l.color;
            os << ", \"dxf70\": " << l.dxf70
               << ", \"frozen\": " << (l.frozen ? "true" : "false")
               << ", \"off\": " << (l.off ? "true" : "false")
               << ", \"frozenInNew\": " << (l.frozen_in_new ? "true" : "false")
               << ", \"locked\": " << (l.locked ? "true" : "false");
            if (l.plot_flag.has_value())
                os << ", \"plotFlag\": " << (*l.plot_flag ? "true" : "false");
            if (l.line_weight_raw.has_value())
                os << ", \"lineWeightRaw\": " << *l.line_weight_raw;
            os << ", \"xrefRef\": " << (l.xref_ref ? "true" : "false")
               << ", \"xrefResolved\": " << l.xref_resolved
               << ", \"xrefDep\": " << (l.xref_dep ? "true" : "false");

            os << ", \"linetypeHandle\": \"" << hex(l.layer_ltype_handle) << '"';
            if (!l.layer_linetype_name.empty())
                os << ", \"linetypeName\": \"" << JsonEscape(l.layer_linetype_name) << '"';
            if (l.layer_plot_style_handle != 0)
                os << ", \"plotStyleHandle\": \"" << hex(l.layer_plot_style_handle) << '"';
            if (!l.layer_plot_style_name.empty())
                os << ", \"plotStyleName\": \"" << JsonEscape(l.layer_plot_style_name) << '"';
            if (l.layer_material_handle != 0)
                os << ", \"materialHandle\": \"" << hex(l.layer_material_handle) << '"';
            if (!l.layer_material_name.empty())
                os << ", \"materialName\": \"" << JsonEscape(l.layer_material_name) << '"';
            if (l.layer_visual_style_handle != 0)
                os << ", \"visualStyleHandle\": \"" << hex(l.layer_visual_style_handle) << '"';
            if (!l.layer_visual_style_name.empty())
                os << ", \"visualStyleName\": \"" << JsonEscape(l.layer_visual_style_name)
                   << '"';
            os << '}' << (i + 1 < layers.size() ? "," : "") << '\n';
        }
        os << "  },\n";

        os << "  \"blocks\": [\n";
        for (std::size_t i = 0; i < blocks.size(); ++i) {
            const auto& b = *blocks[i];
            const bool anon_dim = b.anonymous && b.name == "*D";
            os << "    {\"handle\": \"" << hex(b.handle) << "\", \"name\": \""
               << JsonEscape(b.name) << "\", \"anonymous\": "
               << (b.anonymous ? "true" : "false") << ", \"anonymousDimBlock\": "
               << (anon_dim ? "true" : "false") << ", \"entityCount\": "
               << (b.owned_resolved ? b.owned.size() : std::size_t{0}) << '}'
               << (i + 1 < blocks.size() ? "," : "") << '\n';
        }
        os << "  ],\n";

        os << "  \"vports\": [\n";
        const auto point2 = [&os](const char* key, const dwg::api::Point& p) {
            os << ", \"" << key << "\": [" << JsonNumber(p.x) << ", " << JsonNumber(p.y) << ']';
        };
        const auto point3 = [&os](const char* key, const dwg::api::Point& p) {
            os << ", \"" << key << "\": [" << JsonNumber(p.x) << ", " << JsonNumber(p.y)
               << ", " << JsonNumber(p.z) << ']';
        };
        for (std::size_t i = 0; i < vports.size(); ++i) {
            const auto& v = *vports[i];
            const auto& d = v.vport;
            os << "    {\"handle\": \"" << hex(v.handle) << "\", \"name\": \""
               << JsonEscape(v.name) << '"'
               << ", \"captured\": " << (vport_values_axis ? "false" : "true")
               << ", \"valuesCommitted\": " << (vport_values_axis ? "true" : "false")
               << ", \"viewSize\": " << JsonNumber(v.view_size)
               << ", \"viewWidth\": " << JsonNumber(v.view_width)
               << ", \"aspectRatio\": " << JsonNumber(v.aspect_ratio);
            point2("viewCenter", d.view_center);
            point3("viewTarget", d.view_target);
            point3("viewDirection", d.view_direction);
            os << ", \"twist\": " << JsonNumber(v.view_twist)
               << ", \"lensLength\": " << JsonNumber(v.lens_length)
               << ", \"frontClipZ\": " << JsonNumber(v.front_clip_z)
               << ", \"backClipZ\": " << JsonNumber(v.back_clip_z)
               << ", \"viewMode\": " << v.view_mode
               << ", \"renderMode\": " << v.render_mode;
            point2("lowerLeft", d.lower_left);
            point2("upperRight", d.upper_right);
            os << ", \"ucsFollow\": " << (d.ucs_follow ? "true" : "false")
               << ", \"circleZoom\": " << v.circle_zoom;
            os << ", \"fastZoom\": " << (d.fast_zoom ? "true" : "false")
               << ", \"ucsIcon\": " << d.ucs_icon
               << ", \"gridMode\": " << (d.grid_mode ? "true" : "false");
            point2("gridUnit", d.grid_unit);
            os << ", \"snapMode\": " << (d.snap_mode ? "true" : "false")
               << ", \"snapStyle\": " << (d.snap_style ? "true" : "false")
               << ", \"snapIsoPair\": " << d.snap_isopair
               << ", \"snapAngle\": " << JsonNumber(d.snap_angle);
            point2("snapBase", d.snap_base);
            point2("snapUnit", d.snap_unit);
            os << ", \"ucsAtOrigin\": " << (d.ucs_at_origin ? "true" : "false")
               << ", \"ucsVp\": " << (d.ucs_vp ? "true" : "false");
            point3("ucsOrigin", d.ucs_origin);
            point3("ucsXDir", d.ucs_x_dir);
            point3("ucsYDir", d.ucs_y_dir);
            os << ", \"ucsElevation\": " << JsonNumber(d.ucs_elevation)
               << ", \"ucsOrthoView\": " << d.ucs_ortho_view
               << ", \"xrefResolved\": " << v.xref_resolved;

            if (!vport_values_axis && v.lights_anchor_bit >= 0 && v.xref_start_bit >= 0) {
                os << ", \"lightsAnchorBit\": " << v.lights_anchor_bit
                   << ", \"xrefStartBit\": " << v.xref_start_bit
                   << ", \"visualStyleHandle\": " << v.visual_style_handle;
            }
            os << ", \"hasR2007aFields\": " << (v.has_r2007a_fields ? "true" : "false");
            if (v.has_r2007a_fields) {
                os << ", \"useDefaultLights\": " << (d.use_default_lights ? "true" : "false")
                   << ", \"defaultLightingType\": " << d.default_lighting_type
                   << ", \"brightness\": " << JsonNumber(d.brightness)
                   << ", \"contrast\": " << JsonNumber(d.contrast)
                   << ", \"ambientColorIndex\": " << d.ambient_color_index
                   << ", \"ambientColorRgb\": " << d.ambient_color_rgb
                   << ", \"ambientColorFlag\": " << static_cast<int>(d.ambient_color_flag)
                   << ", \"gridFlags\": " << v.grid_flags
                   << ", \"gridMajor\": " << v.grid_major;
            }
            os << '}' << (i + 1 < vports.size() ? "," : "") << '\n';
        }
        os << "  ],\n";

        os << "  \"tableStyles\": [\n";
        const auto rgb24 = [](std::uint32_t rgb) { return rgb & 0x00FFFFFFu; };
        const auto emit_triple_color = [&](const dwg::api::TableStyleColorInfo& c) {
            os << "{\"index\":" << c.index << ",\"rgb\":" << rgb24(c.rgb)
               << ",\"flag\":" << static_cast<int>(c.flag) << '}';
        };
        const auto emit_cmc_color = [&](const char* key,
                                        const dwg::api::TableStyleColorInfo& c) {
            os << ",\"" << key << "\":{\"index\":" << c.index
               << ",\"rgb\":" << rgb24(c.rgb) << '}';
        };
        const auto emit_cell_style =
            [&](const dwg::api::TableStyleCellStyleInfo& st) {
                os << '{';
                os << "\"type\":" << st.type
                   << ",\"dataFlags\":" << st.data_flags
                   << ",\"numBorders\":" << st.num_borders;
                if (st.data_flags != 0) {
                    os << ",\"propertyOverrideFlags\":" << st.property_override_flags
                       << ",\"mergeFlags\":" << st.merge_flags;
                    emit_cmc_color("backgroundColor", st.background_color);
                    os << ",\"contentLayout\":" << st.content_layout;
                    if (st.has_content_format) {
                        const auto& cf = st.content_format;
                        os << ",\"contentFormat\":{"
                           << "\"propertyOverrideFlags\":" << cf.property_override_flags
                           << ",\"propertyFlags\":" << cf.property_flags
                           << ",\"valueDataType\":" << cf.value_data_type
                           << ",\"valueUnitType\":" << cf.value_unit_type
                           << ",\"valueFormatString\":\""
                           << JsonEscape(cf.value_format_string) << '"'
                           << ",\"rotation\":" << JsonNumber(cf.rotation)
                           << ",\"blockScale\":" << JsonNumber(cf.block_scale)
                           << ",\"cellAlignment\":" << cf.cell_alignment;
                        emit_cmc_color("contentColor", cf.content_color);
                        os << ",\"textHeight\":" << JsonNumber(cf.text_height)
                           << ",\"valueStyle\":\"" << JsonEscape(cf.value_style) << "\"}";
                    }
                    if (!st.margins.empty()) {
                        os << ",\"marginOverrideFlags\":" << st.margin_override_flags
                           << ",\"margins\":[";
                        for (std::size_t i = 0; i < st.margins.size(); ++i) {
                            if (i != 0) os << ',';
                            os << JsonNumber(st.margins[i]);
                        }
                        os << ']';
                    }
                }
                if (!st.borders.empty()) {
                    os << ",\"borders\":[";
                    for (std::size_t i = 0; i < st.borders.size(); ++i) {
                        const auto& b = st.borders[i];
                        if (i != 0) os << ',';
                        os << "{\"indexMask\":" << b.index_mask;
                        if (b.index_mask != 0) {
                            os << ",\"borderOverrides\":" << b.border_overrides
                               << ",\"borderType\":" << b.border_type;
                            os << ",\"color\":{\"index\":" << b.color.index
                               << ",\"rgb\":" << rgb24(b.color.rgb) << '}';
                            os << ",\"lineWeight\":" << b.line_weight
                               << ",\"borderLineType\":" << b.border_line_type
                               << ",\"visible\":" << b.visible
                               << ",\"doubleLineSpacing\":"
                               << JsonNumber(b.double_line_spacing);
                        }
                        os << '}';
                    }
                    os << ']';
                }
                os << '}';
            };

        for (std::size_t i = 0; i < table_styles.size(); ++i) {
            const auto& ts = *table_styles[i];
            os << "    {\"handle\": \"" << hex(ts.handle) << '"';
            if (!ts.name.empty()) {
                os << ", \"name\": \"" << JsonEscape(ts.name) << '"';
            }
            os << ", \"flags\": " << ts.flags
               << ", \"flowDirection\": " << ts.flow_direction
               << ", \"titleSuppressed\": " << (ts.title_suppressed ? 1 : 0)
               << ", \"headerSuppressed\": " << (ts.header_suppressed ? 1 : 0)
               << ", \"captured\": " << (ts.captured ? "true" : "false")
               << ", \"valuesCommitted\": " << (ts.values_committed ? "true" : "false");
            if (ts.captured) {
                os << ", \"horizMargin\": " << JsonNumber(ts.horizontal_cell_margin)
                   << ", \"vertMargin\": " << JsonNumber(ts.vertical_cell_margin);
            }

            os << ", \"rows\": [";
            for (std::size_t r = 0; r < ts.rows.size(); ++r) {
                const auto& row = ts.rows[r];
                if (r != 0) os << ',';
                os << "{\"textHeight\":" << JsonNumber(row.text_height)
                   << ",\"alignment\":" << row.alignment;
                if (ts.captured && row.data_type != 0) {
                    os << ",\"dataType\":" << row.data_type;
                }
                if (ts.captured && row.unit_type != 0) {
                    os << ",\"unitType\":" << row.unit_type;
                }
                os << ",\"textColor\":";
                emit_triple_color(row.text_color);
                os << ",\"fillColor\":";
                emit_triple_color(row.fill_color);
                os << ",\"hasBg\":" << (row.has_background ? "true" : "false");

                os << ",\"borderLineWeights\":[";
                for (std::size_t k = 0; k < row.border_line_weights.size(); ++k) {
                    if (k != 0) os << ',';
                    os << row.border_line_weights[k];
                }
                os << "],\"borderColors\":[";
                for (std::size_t k = 0; k < row.border_colors.size(); ++k) {
                    if (k != 0) os << ',';
                    emit_triple_color(row.border_colors[k]);
                }
                os << "],\"borderVisibilities\":[";
                for (std::size_t k = 0; k < row.border_visibilities.size(); ++k) {
                    if (k != 0) os << ',';
                    os << (row.border_visibilities[k] ? "true" : "false");
                }
                os << "]}";
            }
            os << ']';

            if (ts.has_base_cell_style) {
                os << ",\"baseCellStyle\":";
                emit_cell_style(ts.base_cell_style);
            }
            if (!ts.override_cell_styles.empty()) {
                os << ",\"overrideCellStyles\":[";
                for (std::size_t j = 0; j < ts.override_cell_styles.size(); ++j) {
                    const auto& ovr = ts.override_cell_styles[j];
                    if (j != 0) os << ',';
                    os << "{\"bl3\":" << ovr.bl3 << ",\"style\":";
                    emit_cell_style(ovr.style);
                    os << '}';
                }
                os << ']';
            }
            os << '}' << (i + 1 < table_styles.size() ? "," : "") << '\n';
        }
        os << "  ],\n";
    }

    os << "  \"diagnostics\": [\n";
    const auto& diags = db.Diagnostics();
    for (std::size_t i = 0; i < diags.size(); ++i) {
        os << "    \"" << JsonEscape(diags[i]) << '"' << (i + 1 < diags.size() ? "," : "") << '\n';
    }
    os << "  ]\n";
    os << "}\n";

    dwg::core::io::WriteFailure failure = dwg::core::io::WriteFailure::kNone;
    if (dwg::core::io::WriteText(path, os.str(), &failure)) return true;
    if (failure == dwg::core::io::WriteFailure::kOpenTemp) {
        std::cerr << "错误: 无法写入 " << path << '\n';
    } else {
        std::cerr << "错误: 写入失败 " << path << '\n';
    }
    return false;
}

int RunVars(const Invocation& inv) {
    const auto db = OpenDrawing(inv.input);
    if (db == nullptr) return kExitFailure;
    std::ostringstream os;
    os << std::setprecision(12) << "HEADER_VARS: LTSCALE=" << db->LtScale()
       << " CELTSCALE=" << db->Celtscale() << " PSLTSCALE=" << (db->PsltScale() ? 1 : 0) << '\n';
    std::cout << os.str();

    for (const auto& name : db->HeaderVarNames())
        std::cout << "HVAR " << name << '=' << OneLine(db->HeaderVarText(name)) << '\n';
    return kExitSuccess;
}

int RunDiagnostics(const Invocation& inv) {
    const auto db = OpenDrawing(inv.input);
    if (db == nullptr) return kExitFailure;

    for (const auto& d : db->DiagnosticEntries()) {
        const char* tag = d.level == dwg::api::Database::DiagnosticLevel::kError ? "error"
                          : d.level == dwg::api::Database::DiagnosticLevel::kWarning ? "warn"
                                                                                     : "info";
        std::cout << '[' << tag << "] " << d.text << '\n';
    }
    const auto counts = db->DiagnosticSummary();
    std::cout << "汇总: error " << counts.errors << " · warn " << counts.warnings
              << " · info " << counts.infos << '\n';
    return kExitSuccess;
}

}
