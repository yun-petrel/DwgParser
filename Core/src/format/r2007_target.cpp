#include "version_conversion_internal.hpp"

#include <algorithm>
#include <cstring>
#include <span>
#include <string>
#include <string_view>

#include "dwg/core/format/build_sections.hpp"
#include "dwg/core/format/objfree_space.hpp"
#include "dwg/core/format/r2000_stream_rebuild.hpp"
#include "dwg/core/format/r2004_target_header.hpp"
#include "dwg/core/format/info_sections.hpp"
#include "dwg/core/format/r2007_writer.hpp"

namespace dwg::core::version_conversion_detail {
namespace {

using format::BuildSection;

#include "r2007_appinfo_history.inc"

bool NameEq(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        char x = a[i];
        char y = b[i];
        if (x >= 'A' && x <= 'Z') x = static_cast<char>(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = static_cast<char>(y - 'A' + 'a');
        if (x != y) return false;
    }
    return true;
}

std::vector<std::uint8_t> SynthesizeObjFreeSpace53() {
    std::vector<std::uint8_t> out(53, 0);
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
    put32(0, 0xFFFF0000u);
    put32(4, 0xFFFF0000u);
    put64(8, 0);
    put32(16, 0);
    out[20] = 4;
    put64(21, 50);
    put64(29, 100);
    put64(37, 2);
    put64(45, 0xFFFFFFFF);
    return out;
}

void PatchSignature(std::vector<std::uint8_t>& header, DwgVersion target) {
    const auto sig = VersionSignature(target);
    if (header.size() < 6 || sig.size() < 6) return;
    std::memcpy(header.data(), sig.data(), 6);
}

std::vector<std::uint8_t> BuildR2007PlainHeaderForPreR2004(DwgVersion target) {
    auto header = format::BuildR2004HeaderTemplate(target);
    header[0x0B] = 0x32;
    header[0x14] = 0x00;
    header[0x15] = 0x00;
    header[0x16] = 0x21;
    header[0x17] = 0xFF;
    header[0x34] = 0x02;
    header[0x35] = 0x02;
    header[0x38] = 0x79;
    header[0x39] = 0x01;
    return header;
}

}

bool BuildR2007Target(const Canonical& doc, DwgVersion target, ConvertStats& stats,
                      std::vector<std::uint8_t>* out, Diagnostics& diags) {
    if (out == nullptr || target != DwgVersion::kAc1021) return false;
    format::R2007Writer::BuildRequest request;
    if (doc.source == DwgVersion::kAc1015) {
        request.plain_header = BuildR2007PlainHeaderForPreR2004(target);
        stats.notes.push_back("R2007 容器：R2000 源明文头按 R2007 布局重建（0x40+ 清零）");
    } else {
        request.plain_header = doc.plain_header;
        PatchSignature(request.plain_header, target);
    }
    request.preview_source_address = doc.preview_page_address;
    request.sections.reserve(doc.sections.size() + 2);
    const bool drop_acds =
        static_cast<std::uint16_t>(target) < static_cast<std::uint16_t>(DwgVersion::kAc1027);
    for (const auto& s : doc.sections) {
        if (s.name == "AcDb:Handles" || s.name == "AcDb:AcDbObjects") continue;
        if (drop_acds && NameEq(s.name, "AcDb:AcDsPrototype_1b")) {
            ++stats.sections_dropped;
            stats.notes.push_back(
                "R2007 容器：AcDsPrototype_1b 属 AC1027+ 族，按目标档剔除"
                "（ACIS 负载已内嵌回实体帧；未回填的族已在帧重编码具名拒）");
            continue;
        }
        BuildSection sec = s;
        if (NameEq(sec.name, "AcDb:ObjFreeSpace") && sec.content.size() == 89 &&
            doc.source >= DwgVersion::kAc1024) {
            sec.content = format::DowngradeObjFreeSpace89To53(sec.content);
            stats.notes.push_back("R2007 容器：AcDb:ObjFreeSpace 89B→53B（AC1021 版式）");
        } else if (NameEq(sec.name, "AcDb:ObjFreeSpace") && sec.content.size() < 53 &&
                   doc.source == DwgVersion::kAc1015) {
            sec.content = SynthesizeObjFreeSpace53();
            stats.notes.push_back("R2007 容器：R2000 源无统计块，合成 AcDb:ObjFreeSpace 53B");
        }
        request.sections.push_back(std::move(sec));
    }
    if (doc.source == DwgVersion::kAc1015) {

        const int added = format::AddMissingR2004InfoSections(request.sections);
        if (added > 0) {
            stats.notes.push_back("R2007 容器：R2000 源补信息小节 " + std::to_string(added) +
                                  " 枚（C# AddMissing 同谱）");
        }
    }

    bool has_appinfo_history = false;
    for (const auto& s : request.sections) {
        if (NameEq(s.name, "AcDb:AppInfoHistory")) has_appinfo_history = true;
    }
    if (!has_appinfo_history) {
        request.sections.push_back(
            BuildSection{"AcDb:AppInfoHistory",
                         std::vector<std::uint8_t>(
                             kAppInfoHistoryR2007,
                             kAppInfoHistoryR2007 + sizeof(kAppInfoHistoryR2007))});
        stats.notes.push_back("R2007 容器：补入 AcDb:AppInfoHistory 定值 1068B（t0951）");
    }

    if (!format::ReencodeTargetInfoSections(request.sections, doc.source, target, diags, &stats)) return false;
    request.sections.push_back(BuildSection{"AcDb:AcDbObjects", doc.objects});
    request.sections.push_back(
        BuildSection{"AcDb:Handles", format::EncodeR2000ObjectMap(doc.handle_pairs, true)});
    auto built = format::R2007Writer::TryBuildFromSections(request, diags);
    if (!built) return false;
    *out = std::move(*built);

    stats.sections_carried += static_cast<int>(doc.sections.size());
    return true;
}

}
