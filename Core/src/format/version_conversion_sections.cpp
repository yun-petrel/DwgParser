#include "version_conversion_internal.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/format/header_vars.hpp"
#include "dwg/core/format/r2004_target_header.hpp"

namespace dwg::core::version_conversion_detail {

bool PatchHeaderSection(Canonical& doc, DwgVersion target, ConvertStats& stats,
                        Diagnostics& diags, const R2000VxPlan* vx_plan) {

    if (std::getenv("DWG_SKIP_HEADER_PATCH") != nullptr) {
        stats.notes.push_back("诊断：跳过 Header 节重编码");
        return true;
    }
    for (auto& s : doc.sections) {
        if (s.name != "AcDb:Header") continue;

        format::HvBag bag;
        try {
            bag = format::DecodeHeaderVarsFull(s.content, doc.source);
        } catch (const std::exception& ex) {
            diags.Error("跨版本转换：Header 节头变量解码异常（" + std::string(ex.what()) +
                        "），拒绝按源字节搬运");
            return false;
        }
        if (bag.empty()) {
            diags.Error("跨版本转换：Header 节头变量解码为空，拒绝按源字节搬运");
            return false;
        }

        if (target == DwgVersion::kAc1015 && doc.source != DwgVersion::kAc1015) {
            SynthesizeR2000VxHeaderVars(doc, vx_plan, bag, stats);
        }

        if (target == DwgVersion::kAc1018 && doc.source < DwgVersion::kAc1018) {
            const auto nod = format::FindNodSubDictionaryHandles(
                doc.objects, std::span<const std::pair<std::uint64_t, std::uint32_t>>(
                                 doc.handle_pairs),
                doc.source);
            if (nod.color != 0 && bag.find("DICTIONARY_COLOR") == bag.end()) {
                bag["DICTIONARY_COLOR"] = format::HvHandle{5, nod.color};
                stats.notes.push_back("Header：DICTIONARY_COLOR=(5," +
                                      std::to_string(nod.color) + ") 自 NOD 派生回填");
            }
            if (nod.material != 0 && bag.find("DICTIONARY_MATERIAL") == bag.end()) {
                bag["DICTIONARY_MATERIAL"] = format::HvHandle{5, nod.material};
                stats.notes.push_back("Header：DICTIONARY_MATERIAL=(5," +
                                      std::to_string(nod.material) + ") 自 NOD 派生回填");
            }
        }

        if (target == DwgVersion::kAc1021 && doc.source < DwgVersion::kAc1021 &&
            std::getenv("DWG_NO_HV_DEFAULTS") == nullptr) {
            const auto setI = [&bag](const char* k, std::int64_t v) { bag[k] = v; };
            const auto setD = [&bag](const char* k, double v) { bag[k] = v; };
            setI("DGNFRAME", 1);
            setI("DWFFRAME", 1);
            setD("DIMFXL", 1.0);
            setI("LIGHTGLYPHDISPLAY", 1);
            setI("LOFTNORMALS", 1);
            setI("SHOWHIST", 1);
            setI("TILEMODELIGHTSYNCH", 1);
            setI("trailer_flag", 1);
            setI("LOFTPARAM", 7);
            setI("unknown_22", 10);
            setI("TIMEZONE", -8000);
            setD("LATITUDE", 37.795);
            setD("LONGITUDE", -122.394);
            setD("LENSLENGTH", 50.0);
            setD("LOFTANG1", 1.5708);
            setD("LOFTANG2", 1.5708);
            setD("DIMJOGANG", 0.785398);
            setD("PSOLHEIGHT", 4.0);
            setD("PSOLWIDTH", 0.25);
            setD("STEPSIZE", 6.0);
            setD("STEPSPERSEC", 2.0);
            setD("unknown_23", 1.0);
            setD("_3DDWFPREC", 2.0);
            bag["REALWORLDSCALE"] = true;
            bag["DIMTFILLCLR"] = format::HvCmc{0, -1056964608, 0, "", ""};
            bag["INTERFERECOLOR"] = format::HvCmc{0, -1023410175, 0, "", ""};
            stats.notes.push_back("Header：AC1021 补 R2007 出厂默认 25 项（t0951 实验）");
        }
        s.content = format::EncodeHeaderVarsFull(bag, target);
        ++stats.sections_reencoded;
        return true;
    }

    diags.Error("跨版本转换：源无 AcDb:Header 节，无法按目标档重发头变量，拒绝转换");
    return false;
}

void PatchTemplateSection(Canonical& doc, DwgVersion target, ConvertStats& stats) {
    if (target != DwgVersion::kAc1021) return;
    static constexpr std::uint8_t kR2007Template[6] = {0x01, 0x00, 0x00, 0x00, 0x01, 0x00};
    for (auto& s : doc.sections) {
        if (s.name != "AcDb:Template") continue;
        if (s.content.size() == sizeof(kR2007Template) &&
            std::equal(std::begin(kR2007Template), std::end(kR2007Template), s.content.begin()))
            return;
        s.content.assign(std::begin(kR2007Template), std::end(kR2007Template));
        stats.notes.push_back("Header：AcDb:Template 按 R2007 六字节形重写（t0951）");
        return;
    }
}

}
