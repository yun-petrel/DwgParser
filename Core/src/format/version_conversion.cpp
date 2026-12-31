#include "dwg/core/format/version_conversion.hpp"
#include "version_conversion_internal.hpp"

#include "dwg/core/format/file_header.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <fstream>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

#include "dwg/core/compression/rs_encoder.hpp"
#include "dwg/core/format/build_sections.hpp"
#include "dwg/core/format/container_r2000.hpp"
#include "dwg/core/format/container_r2004.hpp"
#include "dwg/core/format/container_r2007.hpp"
#include "dwg/core/format/class_table.hpp"
#include "dwg/core/format/file_header.hpp"
#include "dwg/core/format/header_vars.hpp"
#include "dwg/core/format/objfree_space.hpp"
#include "dwg/core/format/r2000_stream_rebuild.hpp"
#include "dwg/core/format/r2000_writer.hpp"
#include "dwg/core/format/r2004_target_header.hpp"
#include "dwg/core/format/r2004_writer.hpp"
#include "dwg/core/format/r2007_writer.hpp"
#include "dwg/core/format/r2010_writer.hpp"
#include "dwg/core/format/r2013_writer.hpp"
#include "dwg/core/format/r2018_writer.hpp"
#include "dwg/core/format/info_sections.hpp"
#include "dwg/core/objects/handle_map.hpp"

namespace dwg::core {
using namespace version_conversion_detail;

namespace format {

ObjFreeSpace53Fields ReadObjFreeSpace53Fields(std::span<const std::uint8_t> section) {
    ObjFreeSpace53Fields fields;
    if (section.size() < 53) return fields;
    const auto u32 = [section](std::size_t off) {
        return static_cast<std::uint32_t>(section[off]) |
               (static_cast<std::uint32_t>(section[off + 1]) << 8) |
               (static_cast<std::uint32_t>(section[off + 2]) << 16) |
               (static_cast<std::uint32_t>(section[off + 3]) << 24);
    };
    fields.numhandles = u32(4);
    fields.td_lo = u32(8);
    fields.td_hi = u32(12);
    return fields;
}

std::vector<std::uint8_t> BuildObjFreeSpace89(const ObjFreeSpace53Fields& fields) {

    std::vector<std::uint8_t> out(89, 0);
    const auto put32 = [&out](std::size_t off, std::uint32_t v) {
        out[off] = static_cast<std::uint8_t>(v & 0xFF);
        out[off + 1] = static_cast<std::uint8_t>((v >> 8) & 0xFF);
        out[off + 2] = static_cast<std::uint8_t>((v >> 16) & 0xFF);
        out[off + 3] = static_cast<std::uint8_t>((v >> 24) & 0xFF);
    };
    const auto put64 = [&put32](std::size_t off, std::uint64_t v) {
        put32(off, static_cast<std::uint32_t>(v & 0xFFFFFFFFu));
        put32(off + 4, static_cast<std::uint32_t>(v >> 32));
    };
    put64(8, fields.numhandles);
    put32(16, fields.td_lo);
    put32(20, fields.td_hi);
    out[24] = 4;
    put64(25, 0x32);
    put64(41, 0x64);
    put64(57, 0x200);
    put64(73, 0xFFFFFFFF);
    return out;
}

std::vector<std::uint8_t> DowngradeObjFreeSpace89To53(std::span<const std::uint8_t> in) {

    std::vector<std::uint8_t> out(53, 0);
    if (in.size() < 81) return out;
    const auto cpy = [&out, &in](std::size_t dst, std::size_t src, std::size_t n) {
        for (std::size_t i = 0; i < n; ++i) out[dst + i] = in[src + i];
    };
    cpy(0, 0, 4);
    cpy(4, 8, 4);
    cpy(8, 16, 4);
    cpy(12, 20, 4);

    out[20] = 4;
    cpy(21, 25, 8);
    cpy(29, 41, 8);
    cpy(37, 57, 8);
    cpy(45, 73, 8);
    return out;
}

}

namespace {

std::string CanonicalName(const std::string& raw) {
    if (raw.compare(0, 5, "AcDb:") == 0) return raw;
    if (raw == "Objects") return "AcDb:AcDbObjects";
    if (raw == "AuxData") return "AcDb:AuxData";
    return "AcDb:" + raw;
}

int R2000Slot(const std::string& raw) {
    static const std::map<std::string, int> kSlots{{"Header", 0},   {"Classes", 1},
                                                  {"Handles", 2},   {"ObjFreeSpace", 3},
                                                  {"Template", 4},  {"AuxHeader", 5}};
    const auto it = kSlots.find(raw);
    return it == kSlots.end() ? -1 : it->second;
}

std::string R2000ShortName(const std::string& canonical) {
    const std::string raw = canonical.compare(0, 5, "AcDb:") == 0
                                ? canonical.substr(5)
                                : canonical;
    if (raw == "AcDbObjects") return "Objects";
    if (raw == "Header" || raw == "Classes" || raw == "Handles" || raw == "ObjFreeSpace" ||
        raw == "Template" || raw == "AuxHeader" || raw == "AuxData") {
        return raw;
    }
    return {};
}

std::vector<std::uint8_t> FirstBytes(std::span<const std::uint8_t> source, std::size_t n) {
    std::vector<std::uint8_t> out(n, 0);
    const auto len = std::min(n, source.size());
    if (len > 0) std::memcpy(out.data(), source.data(), len);
    return out;
}

void PatchSignature(std::vector<std::uint8_t>& header, DwgVersion target) {
    const auto sig = VersionSignature(target);
    if (header.size() < 6 || sig.size() < 6) return;
    std::memcpy(header.data(), sig.data(), 6);
}

std::vector<std::pair<std::uint64_t, std::uint32_t>> ToPairs(
    const std::vector<objects::HandleOffset>& items) {
    std::vector<std::pair<std::uint64_t, std::uint32_t>> out;
    out.reserve(items.size());
    for (const auto& h : items) out.emplace_back(h.handle, h.offset);
    return out;
}

bool ExtractR2000(std::span<const std::uint8_t> source, Diagnostics& diags, Canonical& doc) {
    auto parsed = format::ContainerR2000::TryParse(source, diags);
    if (!parsed) return false;
    doc.plain_header = FirstBytes(source, 0x80);
    doc.second_header = FirstBytes(source, 0x100);
    for (const auto& s : parsed->Sections()) {
        format::BuildSection b;
        b.name = CanonicalName(s.Name());
        b.content.assign(s.Data().begin(), s.Data().end());
        b.record_number = R2000Slot(s.Name());
        doc.sections.push_back(std::move(b));
    }

    std::uint32_t stream_begin = 0;
    std::uint32_t stream_end = 0;
    for (const auto& r : parsed->Records()) {
        if (r.name == "Classes" && r.address != 0 && r.size != 0) {
            stream_begin = r.address + r.size;
        }
    }
    if (stream_begin == 0 || stream_begin > source.size()) {
        diags.Warn("跨版本转换：R2000 源找不到 Classes 后的对象流");
        return false;
    }
    std::uint64_t nearest = source.size();
    for (const auto& r : parsed->Records()) {
        if (r.address == 0 || r.size == 0) continue;
        const auto addr = static_cast<std::uint64_t>(r.address);
        if (addr > stream_begin) nearest = std::min(nearest, addr);
    }
    stream_end = static_cast<std::uint32_t>(nearest);
    if (stream_end <= stream_begin || stream_end > source.size()) {
        diags.Warn("跨版本转换：R2000 对象流边界不合形");
        return false;
    }
    doc.objects.assign(source.begin() + stream_begin, source.begin() + stream_end);

    const format::Section* hs = nullptr;
    for (const auto& s : parsed->Sections()) {
        if (s.Name() == "Handles") { hs = &s; break; }
    }
    if (hs == nullptr) {
        diags.Warn("跨版本转换：R2000 源没有 Handles 节");
        return false;
    }
    doc.handles.assign(hs->Data().begin(), hs->Data().end());
    for (const auto& h : objects::ParseHandleOffsets(hs->Data(), diags)) {
        if (h.offset < stream_begin) continue;
        doc.handle_pairs.emplace_back(h.handle, h.offset - stream_begin);
    }
    return true;
}

bool ExtractR2004(std::span<const std::uint8_t> source, DwgVersion version,
                  Diagnostics& diags, Canonical& doc) {
    auto parsed = format::ContainerR2004::TryParse(source, version, diags);
    if (!parsed) return false;
    doc.plain_header = FirstBytes(source, 0x80);
    doc.second_header = FirstBytes(source, 0x100);
    for (const auto& s : parsed->Sections()) {
        format::BuildSection b;
        b.name = CanonicalName(s.Name());
        b.content.assign(s.Data().begin(), s.Data().end());
        for (const auto& d : parsed->Descriptors()) {
            if (d.name != s.Name()) continue;
            b.type_id = d.type_id;
            b.capacity = d.max_decompressed_page_size;
            b.unknown = d.unknown;
            b.encrypted = d.encrypted;
            break;
        }
        doc.sections.push_back(std::move(b));
    }
    const auto* objects = parsed->FindSection("AcDb:AcDbObjects");
    const auto* handles = parsed->FindSection("AcDb:Handles");
    if (objects == nullptr || handles == nullptr) {
        diags.Warn("跨版本转换：R2004 源缺 AcDbObjects/Handles 节");
        return false;
    }
    doc.objects.assign(objects->Data().begin(), objects->Data().end());
    doc.handles.assign(handles->Data().begin(), handles->Data().end());
    doc.handle_pairs = ToPairs(objects::ParseHandleOffsets(handles->Data(), diags));

    for (const auto& d : parsed->Descriptors()) {
        if (d.name != "AcDb:Preview" || d.pages.empty()) continue;
        for (const auto& e : parsed->PageMap()) {
            if (e.number == d.pages.front().number) doc.preview_page_address = e.address;
        }
        break;
    }
    return true;
}

bool ExtractR2007(std::span<const std::uint8_t> source, Diagnostics& diags, Canonical& doc) {
    auto parsed = format::ContainerR2007::TryParse(source, diags);
    if (!parsed) return false;
    doc.plain_header = FirstBytes(source, 0x80);
    doc.second_header = FirstBytes(source, 0x100);
    for (const auto& s : parsed->Sections()) {
        auto content = parsed->ReadSection(source, s.name, diags);
        if (!content) {
            diags.Warn("跨版本转换：R2007 节解压失败 " + s.name);
            return false;
        }
        format::BuildSection b;
        b.name = CanonicalName(s.name);
        b.content = std::move(content->MutableData());
        b.max_size = s.max_size;
        b.encoded = s.encoded;
        b.hashcode = s.hashcode;
        b.unknown64 = s.unknown;
        doc.sections.push_back(std::move(b));
    }
    auto objects = parsed->ReadSection(source, "AcDb:AcDbObjects", diags);
    auto handles = parsed->ReadSection(source, "AcDb:Handles", diags);
    if (!objects || !handles) {
        diags.Warn("跨版本转换：R2007 源缺 AcDbObjects/Handles 节");
        return false;
    }
    doc.objects = std::move(objects->MutableData());
    doc.handles = std::move(handles->MutableData());
    doc.handle_pairs = ToPairs(objects::ParseHandleOffsets(doc.handles, diags));
    for (const auto& s : parsed->Sections()) {
        if (s.name != "AcDb:Preview" || s.pages.empty()) continue;
        std::uint64_t addr = 0;
        if (parsed->TryGetPageAddress(s.pages.front().number, addr)) {
            doc.preview_page_address = addr;
        }
        break;
    }
    return true;
}

bool Extract(std::span<const std::uint8_t> source, DwgVersion version,
             Diagnostics& diags, Canonical& doc) {
    doc.source = version;

    doc.source_bytes.assign(source.begin(), source.end());
    {
        const auto head = source.first(std::min<std::size_t>(0x80, source.size()));
        doc.legacy_codepage = format::FileHeader(head).CodepageGuess();
    }
    if (version == DwgVersion::kAc1015) return ExtractR2000(source, diags, doc);
    if (version == DwgVersion::kAc1021) return ExtractR2007(source, diags, doc);
    if (IsR2004Plus(version)) return ExtractR2004(source, version, diags, doc);
    diags.Warn("跨版本转换：源档不在六档写侧范围");
    return false;
}

bool BuildR2000(const Canonical& doc, DwgVersion target, ConvertStats& stats,
                std::vector<std::uint8_t>* out, Diagnostics& diags) {
    std::vector<format::R2000Writer::SectionEntry> entries;
    auto add = [&entries](std::string name, int slot, std::vector<std::uint8_t> data) {
        format::R2000Writer::SectionEntry e;
        e.name = std::move(name);
        e.record_number = slot;
        e.in_locator = true;
        e.data = std::move(data);
        entries.push_back(std::move(e));
    };
    const auto priority = [](const std::string& n) {
        if (n == "AuxHeader") return 0;
        if (n == "Header") return 1;
        if (n == "Classes") return 2;
        if (n == "ObjFreeSpace") return 4;
        if (n == "Handles") return 5;
        if (n == "Template") return 6;
        return 3;
    };
    bool handles_seen = false;
    for (const auto& s : doc.sections) {
        if (s.name == "AcDb:AcDbObjects") continue;
        if (s.name == "AcDb:Handles") {
            add("Handles", 2, {});
            handles_seen = true;
            continue;
        }
        if (s.name == "AcDb:AcDsPrototype_1b") {
            ++stats.sections_dropped;
            stats.notes.push_back(
                "R2000 目标：AcDb:AcDsPrototype_1b 属 AC1027+ 族且无 R2000 槽位，按目标档剔除"
                "（外置 ACIS 负载已具名拒/内嵌回实体帧）");
            continue;
        }
        const auto short_name = R2000ShortName(s.name);
        if (short_name.empty() || R2000Slot(short_name) < 0) {
            ++stats.sections_dropped;
            stats.notes.push_back("R2000 目标无节槽位：" + s.name);
            continue;
        }
        add(short_name, R2000Slot(short_name), s.content);
    }
    if (!handles_seen) add("Handles", 2, {});
    std::stable_sort(entries.begin(), entries.end(), [&](const auto& a, const auto& b) {
        return priority(a.name) < priority(b.name);
    });

    std::size_t locator_count = 0;
    for (const auto& e : entries) if (e.in_locator) ++locator_count;
    const std::size_t header_size = 0x15 + 4 + locator_count * 9 + 2 + 16;

    std::size_t prefix = header_size;
    std::size_t object_index = 0;
    bool placed = false;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        if (priority(entries[i].name) < 4) {
            prefix += entries[i].data.size();
            continue;
        }
        if (!placed) {
            object_index = i;
            entries.insert(entries.begin() + static_cast<std::ptrdiff_t>(i),
                           format::R2000Writer::SectionEntry{});
            auto& object_entry = entries[i];
            object_entry.name = "Objects@stream";
            object_entry.in_locator = false;
            object_entry.data = doc.objects;
            placed = true;
        }
    }
    if (!placed) {
        entries.push_back(format::R2000Writer::SectionEntry{});
        object_index = entries.size() - 1;
        auto& object_entry = entries.back();
        object_entry.name = "Objects@stream";
        object_entry.in_locator = false;
        object_entry.data = doc.objects;
    }
    (void)object_index;
    std::vector<std::pair<std::uint64_t, std::uint32_t>> absolute;
    absolute.reserve(doc.handle_pairs.size());
    for (const auto& [handle, offset] : doc.handle_pairs) {
        absolute.emplace_back(handle, static_cast<std::uint32_t>(prefix + offset));
    }

    if (!absolute.empty()) {
        std::uint32_t first_object_offset = absolute.front().second;
        for (const auto& [handle, offset] : absolute) {
            (void)handle;
            first_object_offset = std::min(first_object_offset, offset);
        }
        for (auto& e : entries) {
            if (e.name != "ObjFreeSpace" || e.data.size() < 20) continue;
            e.data[16] = static_cast<std::uint8_t>(first_object_offset & 0xFF);
            e.data[17] = static_cast<std::uint8_t>((first_object_offset >> 8) & 0xFF);
            e.data[18] = static_cast<std::uint8_t>((first_object_offset >> 16) & 0xFF);
            e.data[19] = static_cast<std::uint8_t>((first_object_offset >> 24) & 0xFF);
            break;
        }
    }
    for (auto& e : entries) {
        if (e.name != "Handles") continue;
        e.data = format::EncodeR2000ObjectMap(absolute);
        break;
    }
    auto header = FirstBytes(doc.plain_header, 0x15);
    PatchSignature(header, target);
    try {
        *out = format::R2000Writer::Build(header, std::move(entries));
    } catch (const std::exception& e) {
        diags.Warn(std::string("R2000 跨版本组装失败：") + e.what());
        return false;
    }

    stats.sections_carried += static_cast<int>(doc.sections.size());
    return true;
}

bool BuildR2004(const Canonical& doc, DwgVersion target, ConvertStats& stats,
                std::vector<std::uint8_t>* out, Diagnostics& diags) {
    format::R2004Writer::BuildRequest request;
    request.version = target;

    const bool from_pre_r2004 = !IsR2004Plus(doc.source);
    if (from_pre_r2004) {
        auto header_template = format::BuildR2004HeaderTemplate(target);
        request.plain_header = FirstBytes(header_template, 0x80);
        request.second_header_source = std::move(header_template);
        stats.notes.push_back(
            "R2004 容器：合成规范明文头+加密二级头模板（不继承 R2000 源 0x100B）");
    } else {
        request.plain_header = doc.plain_header;
        request.second_header_source = doc.second_header.size() >= 0x100
                                           ? doc.second_header
                                           : FirstBytes(doc.second_header, 0x100);
        if (doc.second_header.size() < 0x100) {
            std::memcpy(request.second_header_source.data() + 0xEC,
                        format::kR2004SecondTail.data(), format::kR2004SecondTail.size());
        }
    }

    if (doc.source == DwgVersion::kAc1021) {

        request.second_header_source = format::BuildR2004HeaderTemplate(target);
    }
    if (doc.source == DwgVersion::kAc1021 && request.plain_header.size() >= 0x40) {
        for (std::size_t i = 0x14; i < 0x20; ++i) request.plain_header[i] = 0;
        for (std::size_t i = 0x2C; i < 0x40; ++i) request.plain_header[i] = 0;
        stats.notes.push_back("R2004 容器：AC1021 源的明文头 0x14-0x1F/0x2C-0x3F 按目标档规范化（t0999）");
    }
    PatchSignature(request.plain_header, target);
    request.sections.reserve(doc.sections.size() + 2);
    for (const auto& s : doc.sections) {
        if (s.name == "AcDb:Handles" || s.name == "AcDb:AcDbObjects") continue;
        if (static_cast<std::uint16_t>(target) <
                static_cast<std::uint16_t>(DwgVersion::kAc1027) &&
            s.name == "AcDb:AcDsPrototype_1b") {
            ++stats.sections_dropped;
            stats.notes.push_back(
                "R2004 家族目标：AcDb:AcDsPrototype_1b 属 AC1027+ 族，按目标档剔除"
                "（ACIS 负载已内嵌回实体帧；未回填的族已在帧重编码具名拒）");
            continue;
        }
        format::BuildSection sec = s;
        if (sec.name == "AcDb:ObjFreeSpace" && doc.source == DwgVersion::kAc1015) {

            if (target != DwgVersion::kAc1018) {
                format::ObjFreeSpace53Fields fields =
                    format::ReadObjFreeSpace53Fields(sec.content);
                if (sec.content.size() < 53) {

                    fields.numhandles = doc.handle_pairs.size();
                }
                sec.content = format::BuildObjFreeSpace89(fields);
                diags.Info(std::string("跨版本转换：按 ") + std::string(VersionSignature(target)) +
                           " 版式重发 AcDb:ObjFreeSpace 89B");
            } else {
                if (sec.content.size() < 53) {

                    sec.content.assign(53, 0);
                    const auto put32 = [&sec](std::size_t off, std::uint32_t v) {
                        sec.content[off] = static_cast<std::uint8_t>(v & 0xFF);
                        sec.content[off + 1] = static_cast<std::uint8_t>((v >> 8) & 0xFF);
                        sec.content[off + 2] = static_cast<std::uint8_t>((v >> 16) & 0xFF);
                        sec.content[off + 3] = static_cast<std::uint8_t>((v >> 24) & 0xFF);
                    };
                    const auto put64 = [&put32](std::size_t off, std::uint64_t v) {
                        put32(off, static_cast<std::uint32_t>(v & 0xFFFFFFFFu));
                        put32(off + 4, static_cast<std::uint32_t>(v >> 32));
                    };
                    put32(0, 0xFFFF0000u);
                    put32(4, 0xFFFF0000u);
                    put64(8, 0);
                    put32(16, 0);
                    sec.content[20] = 4;
                    put64(21, 50);
                    put64(29, 100);
                    put64(37, 2);
                    put64(45, 0xFFFFFFFFu);
                    diags.Info("跨版本转换：合成 AcDb:ObjFreeSpace 53B（源档无统计块）");
                }
                if (sec.content.size() >= 20) {
                    sec.content[16] = 0;
                    sec.content[17] = 0;
                    sec.content[18] = 0;
                    sec.content[19] = 0;
                }
            }
        } else if (sec.name == "AcDb:ObjFreeSpace" && target == DwgVersion::kAc1018 &&
                   doc.source >= DwgVersion::kAc1024 && sec.content.size() >= 81) {

            sec.content = format::DowngradeObjFreeSpace89To53(sec.content);
            diags.Info("跨版本转换：AcDb:ObjFreeSpace 89B→53B（AC1018 版式）");
        }
        request.sections.push_back(std::move(sec));
    }
    request.sections.push_back(format::BuildSection{"AcDb:AcDbObjects", doc.objects});

    if (target == DwgVersion::kAc1018) {
        const int dropped = static_cast<int>(std::erase_if(
            request.sections, [](const format::BuildSection& s) {
                return s.name == "AcDb:AppInfoHistory";
            }));
        if (dropped > 0) {
            stats.notes.push_back("R2004 容器：AppInfoHistory 属 R2010+ 族，AC1018 目标剔除 " +
                                  std::to_string(dropped) + " 枚");
        }
        const int added = format::AddMissingR2004InfoSections(request.sections);
        if (added > 0) {
            stats.notes.push_back("R2004 容器：补齐 " + std::to_string(added) +
                                  " 枚信息小节（AC1018 目标；ODA 权威同款）");
        }
    }

    const bool carry_handles =
        doc.source == target && IsR2004Plus(doc.source) && !doc.handles.empty();
    request.sections.push_back(format::BuildSection{
        "AcDb:Handles", carry_handles ? doc.handles
                                      : format::EncodeR2000ObjectMap(doc.handle_pairs)});

    if (from_pre_r2004) {
        const int added = format::AddMissingR2004InfoSections(request.sections);
        if (added > 0) {
            stats.notes.push_back("R2004 容器：补齐 " + std::to_string(added) +
                                  " 枚信息小节（C# R2004SyntheticSections 同谱）");
        }
    }

    if (!format::ReencodeTargetInfoSections(request.sections, doc.source, target, diags, &stats)) return false;

    std::optional<std::vector<std::uint8_t>> built;
    switch (target) {
        case DwgVersion::kAc1024:
            built = format::R2010Writer::TryBuildFromSections(request, diags);
            break;
        case DwgVersion::kAc1027:
            built = format::R2013Writer::TryBuildFromSections(request, diags);
            break;
        case DwgVersion::kAc1032:
            built = format::R2018Writer::TryBuildFromSections(request, diags);
            break;
        default:
            built = format::R2004Writer::TryBuildFromSections(request, diags);
            break;
    }
    if (!built) return false;
    *out = std::move(*built);

    stats.sections_carried += static_cast<int>(doc.sections.size());
    return true;
}

bool BuildR2007(const Canonical& doc, DwgVersion target, ConvertStats& stats,
                std::vector<std::uint8_t>* out, Diagnostics& diags) {

    return BuildR2007Target(doc, target, stats, out, diags);
}

}

bool TryPatchSection(std::span<const std::uint8_t> source, std::string_view section,
                     std::span<const std::uint8_t> new_content,
                     std::vector<std::uint8_t>* out, Diagnostics& diags) {
    if (source.size() < 0x100) {
        diags.Warn("节替换：源图过小");
        return false;
    }
    const auto version = ParseVersionSignature(
        std::string_view(reinterpret_cast<const char*>(source.data()), 6));
    if (!IsR2004Plus(version)) {
        diags.Warn("节替换：仅支持 R2004+ 容器");
        return false;
    }
    auto parsed = format::ContainerR2004::TryParse(source, version, diags);
    if (!parsed) {
        diags.Warn("节替换：源容器解析失败");
        return false;
    }

    format::R2004Writer::BuildRequest request;
    request.version = version;
    request.plain_header.assign(source.begin(), source.begin() + 0x80);
    request.second_header_source.assign(source.begin(), source.begin() + 0x100);

    bool replaced = false;
    for (const auto& d : parsed->Descriptors()) {
        format::BuildSection bs;
        bs.name = d.name;
        bs.type_id = d.type_id;
        bs.capacity = d.max_decompressed_page_size;
        bs.unknown = d.unknown;
        bs.encrypted = d.encrypted;
        if (!d.pages.empty()) bs.record_number = d.pages.front().number;

        const auto* sec = parsed->FindSection(d.name);
        if (sec == nullptr) {
            diags.Warn("节替换：容器缺节 " + d.name);
            return false;
        }
        bs.content.assign(sec->Data().begin(), sec->Data().end());

        if (d.name == section) {
            bs.content.assign(new_content.begin(), new_content.end());
            replaced = true;
        } else {

            bs.payloads.reserve(d.pages.size());
            for (const auto& page : d.pages) {
                std::uint64_t addr = 0;
                for (const auto& e : parsed->PageMap()) {
                    if (e.number == page.number) {
                        addr = e.address;
                        break;
                    }
                }
                if (addr == 0 || addr + 32 + page.compressed_size > source.size()) {
                    diags.Warn("节替换：页 " + std::to_string(page.number) + " 定位失败");
                    return false;
                }
                bs.payloads.emplace_back(
                    source.begin() + static_cast<std::ptrdiff_t>(addr + 32),
                    source.begin() + static_cast<std::ptrdiff_t>(addr + 32 +
                                                                page.compressed_size));
            }
        }
        request.sections.push_back(std::move(bs));
    }
    if (!replaced) {
        diags.Warn("节替换：源图里没有该节 " + std::string(section));
        return false;
    }

    auto built = format::R2004Writer::TryBuildFromSections(request, diags);
    if (!built) return false;
    *out = std::move(*built);
    return true;
}

bool TryConvertVersion(std::span<const std::uint8_t> source, DwgVersion target,
                       std::vector<std::uint8_t>* out, Diagnostics& diags,
                       ConvertStats* stats) {
    ConvertStats local;
    if (stats == nullptr) stats = &local;
    if (out == nullptr) {
        diags.Warn("跨版本转换：输出缓冲为空");
        return false;
    }
    out->clear();

    if (const char* dump_sec = std::getenv("DWG_DUMP_SECTION")) {
        const char* dump_path = std::getenv("DWG_DUMP_OUT");
        const auto version = ParseVersionSignature(
            std::string_view(reinterpret_cast<const char*>(source.data()), 6));
        std::span<const std::uint8_t> data;
        std::vector<std::uint8_t> r2007_bytes;

        std::optional<format::ContainerR2004> parsed4;
        const format::Section* sec = nullptr;
        if (version == DwgVersion::kAc1021) {

            auto parsed7 = format::ContainerR2007::TryParse(source, diags);
            std::optional<format::Section> section;
            if (parsed7) section = parsed7->ReadSection(source, dump_sec, diags);
            if (!section) {
                diags.Warn(std::string("节导出：R2007 源读不动该节 ") + dump_sec);
                return false;
            }
            const auto bytes = section->Data();
            r2007_bytes.assign(bytes.begin(), bytes.end());
            data = r2007_bytes;
        } else {
            parsed4 = format::ContainerR2004::TryParse(source, version, diags);
            if (!parsed4) {
                diags.Warn("节导出：源容器解析失败");
                return false;
            }
            sec = parsed4->FindSection(dump_sec);
            if (sec == nullptr) {
                diags.Warn(std::string("节导出：源图没有该节 ") + dump_sec);
                return false;
            }
            data = sec->Data();
        }
        if (dump_path == nullptr) {
            std::fprintf(stderr, "[dump] %s %zu bytes（未设 DWG_DUMP_OUT，仅报尺寸）\n",
                         dump_sec, data.size());
            return false;
        }
        if (std::FILE* o = std::fopen(dump_path, "wb")) {
            if (!data.empty()) std::fwrite(data.data(), 1, data.size(), o);
            std::fclose(o);
            std::fprintf(stderr, "[dump] %s %zu bytes -> %s\n", dump_sec, data.size(),
                         dump_path);
        }
        return false;
    }

    if (const char* sec = std::getenv("DWG_PATCH_SECTION")) {
        const char* path = std::getenv("DWG_PATCH_CONTENT");
        if (path == nullptr) {
            diags.Warn("节替换：设了 DWG_PATCH_SECTION 但缺 DWG_PATCH_CONTENT");
            return false;
        }
        std::vector<std::uint8_t> content;
        if (std::FILE* f = std::fopen(path, "rb")) {
            std::fseek(f, 0, SEEK_END);
            const long n = std::ftell(f);
            std::fseek(f, 0, SEEK_SET);
            content.resize(n > 0 ? static_cast<std::size_t>(n) : 0);
            if (!content.empty()) content.resize(std::fread(content.data(), 1, content.size(), f));
            std::fclose(f);
        } else {
            diags.Warn(std::string("节替换：读不到内容文件 ") + path);
            return false;
        }
        const bool ok = TryPatchSection(source, sec, content, out, diags);
        stats->notes.push_back(std::string("诊断：节替换 ") + sec + " -> " +
                               std::to_string(content.size()) + " 字节");
        return ok;
    }

    if (const char* in_path = std::getenv("DWG_RS_ENCODE_IN")) {
        const char* out_path = std::getenv("DWG_RS_ENCODE_OUT");
        std::FILE* f = out_path != nullptr ? std::fopen(in_path, "rb") : nullptr;
        if (f == nullptr) {
            diags.Warn("诊断：RS 编码探针需要 DWG_RS_ENCODE_IN + DWG_RS_ENCODE_OUT 且输入可读");
        } else {
            std::fseek(f, 0, SEEK_END);
            const long n = std::ftell(f);
            std::fseek(f, 0, SEEK_SET);
            std::vector<std::uint8_t> raw(n > 0 ? static_cast<std::size_t>(n) : 0);
            if (!raw.empty()) raw.resize(std::fread(raw.data(), 1, raw.size(), f));
            std::fclose(f);
            const auto enc = compression::CompressRs(raw);
            if (std::FILE* o = std::fopen(out_path, "wb")) {
                if (!enc.empty()) std::fwrite(enc.data(), 1, enc.size(), o);
                std::fclose(o);
                std::fprintf(stderr, "[rs] %zu -> %zu bytes -> %s\n", raw.size(), enc.size(),
                             out_path);
            }
        }

        return false;
    }
    if (source.size() < 6) {
        diags.Warn("跨版本转换：源图过小，读不到版本签名");
        return false;
    }
    const auto version = ParseVersionSignature(
        std::string_view(reinterpret_cast<const char*>(source.data()), 6));
    if (!IsSupportedVersion(version)) {
        diags.Warn("跨版本转换：源档不在六档范围");
        return false;
    }
    if (!IsSupportedVersion(target)) {
        diags.Warn("跨版本转换：目标档不在六档范围");
        return false;
    }

    if (version == DwgVersion::kAc1015 && target == DwgVersion::kAc1021) {
        ConvertStats hop;
        std::vector<std::uint8_t> mid;
        if (!TryConvertVersion(source, DwgVersion::kAc1018, &mid, diags, &hop)) return false;
        if (!TryConvertVersion(mid, target, out, diags, stats)) return false;
        stats->notes.insert(stats->notes.end(), hop.notes.begin(), hop.notes.end());
        stats->notes.push_back("跨版本转换：AC1015→AC1021 经 AC1018 两跳（R2000 实体帧升形，t0951）");
        return true;
    }

    if (version == target && std::getenv("DWG_CONVERT_FORCE_REBUILD") == nullptr) {
        out->assign(source.begin(), source.end());
        stats->notes.push_back("源与目标同档，原样返回");
        return true;
    }

    Canonical doc;
    if (!Extract(source, version, diags, doc)) return false;

    doc.legacy_codepage = format::FileHeader(source).CodepageGuess();
    if (doc.legacy_codepage != 0)
        stats->notes.push_back("源文件头声明码页=" + std::to_string(doc.legacy_codepage) +
                               "（写侧串解码第一腿按此直解）");

    if (const char* dump = std::getenv("DWG_CONVERT_DUMP_OBJECTS"); dump != nullptr) {
        try {
            std::ofstream od(std::string(dump) + ".objects.bin", std::ios::binary);
            od.write(reinterpret_cast<const char*>(doc.objects.data()),
                     static_cast<std::streamsize>(doc.objects.size()));
            std::ofstream hb(std::string(dump) + ".handles.bin", std::ios::binary);
            for (const auto& sec : doc.sections) {
                if (sec.name == "AcDb:Handles") {
                    hb.write(reinterpret_cast<const char*>(sec.content.data()),
                             static_cast<std::streamsize>(sec.content.size()));
                }
            }
            std::ofstream hd(std::string(dump) + ".handles.txt");
            for (const auto& [h, off] : doc.handle_pairs) {
                hd << std::hex << h << ' ' << std::dec << off << '\n';
            }
        } catch (...) {
            diags.Info("跨版本转换：对象流诊断导出失败（不影响转换）");
        }
    }

    R2000VxPlan vx_plan;
    if (target == DwgVersion::kAc1015 && doc.source != DwgVersion::kAc1015) {
        vx_plan = BuildR2000VxPlan(doc, diags);
    }
    if (!PatchHeaderSection(doc, target, *stats, diags, &vx_plan)) return false;
    PatchTemplateSection(doc, target, *stats);

    auto class_records = ExtractClassRecords(doc);

    if (std::getenv("DWG_T1077_ZERO_CLASS_VERSION") != nullptr) {
        for (auto& r : class_records) {
            if (r.dxf_name == "ARCALIGNEDTEXT" || r.dxf_name == "TCH_DBCONFIG") {
                r.dwg_version = 0;
                r.maint_version = 0;
            }
        }
    }
    const auto class_rekey = BuildClassRekeyMap(class_records, version, target);

    format::ClassTable source_classes;
    for (const auto& s : doc.sections) {
        if (s.name != "AcDb:Classes") continue;
        source_classes = format::ClassTable::Parse(s.content, doc.source);
        break;
    }
    ReencodeClassesSection(doc, target, class_records, *stats);
    if (!ReencodeObjectStream(doc, target, class_rekey, source_classes, *stats, diags, &vx_plan))
        return false;
    if (target == DwgVersion::kAc1015) return BuildR2000(doc, target, *stats, out, diags);
    if (target == DwgVersion::kAc1021) return BuildR2007(doc, target, *stats, out, diags);
    if (IsR2004Plus(target)) return BuildR2004(doc, target, *stats, out, diags);
    diags.Warn("跨版本转换：目标档无对应容器腿");
    return false;
}

}
