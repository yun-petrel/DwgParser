#include <cctype>
#include <string>
#include <string_view>

#include "dwg/core/format/class_table.hpp"
#include "entity_reader_families.hpp"

namespace dwg::core::objects::families {

bool IsKnownNonEntityObject(std::int16_t type_code) noexcept {

    if (type_code >= 1000) type_code = static_cast<std::int16_t>(type_code - 1000);
    switch (type_code) {

        case 510: case 511: case 508: case 509: case 504: case 507: case 512: case 552:

        case 42: case 500: case 503: case 527: case 568: case 80: case 565:

        case 520: case 521: case 522: case 523: case 524: case 529: case 540:

        case 542: case 543: case 544:

        case 567: case 533: case 518: case 517:

        case 551:

        case 0x47: case 499:
            return true;
        default:
            return false;
    }
}

std::string_view RenderSettingsKindByName(const format::ClassTable* classes,
                                          std::int16_t type_code) noexcept {
    if (classes == nullptr || type_code < 500) return {};
    const auto name = classes->NameOf(type_code);
    if (name.empty()) return {};
    std::string up(name);
    for (auto& c : up) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    if (up.find("MENTALRAY") != std::string::npos) return "MENTALRAY";
    if (up.find("RAPIDRT") != std::string::npos) return "RAPIDRT";
    return {};
}

bool IsArcAlignedTextClass(const format::ClassTable* classes,
                           std::int16_t type_code) noexcept {
    if (classes == nullptr || type_code < 500) return false;
    const auto name = classes->NameOf(type_code);
    if (name.empty()) return false;
    std::string up(name);
    for (auto& c : up) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return up == "ARCALIGNEDTEXT";
}

const char* OpaqueKindByName(const format::ClassTable* classes, std::int16_t type_code) noexcept {
    if (classes == nullptr || type_code < 500) return nullptr;
    const auto name = classes->NameOf(type_code);
    if (name.empty()) return nullptr;
    std::string up(name);
    for (auto& c : up) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    if (up == "WIPEOUTVARIABLES")
        return "WIPEOUTVARIABLES：capture-only（按类名识别，不按数字）";
    if (up == "ACDBPERSSUBENTMANAGER")
        return "ACDBPERSSUBENTMANAGER：capture-only（按类名识别，不按数字）";
    if (up.rfind("ACSH_", 0) == 0)
        return "ACSH_*：capture-only（按类名前缀识别，不按数字）";
    if (up == "ACAD_EVALUATION_GRAPH")
        return "ACAD_EVALUATION_GRAPH：capture-only（按类名识别，不按数字）";
    return nullptr;
}

std::string_view NonEntityObjectName(std::int16_t type_code) noexcept {
    switch (type_code) {
        case 510: return "SECTIONVIEWSTYLE";
        case 511: return "DETAILVIEWSTYLE";
        case 508: return "MATERIAL";
        case 509: return "VISUALSTYLE";
        case 504: return "TABLESTYLE";
        case 507: return "MLEADERSTYLE";
        case 512: return "CELLSTYLEMAP";
        case 552: return "SUN";
        case 42: return "DICTIONARY";
        case 500: return "DICTIONARYWDFLT";
        case 503: return "DICTIONARYVAR";
        case 527: return "FIELDLIST";
        case 568: return "FIELD";
        case 80: return "PLACEHOLDER";
        case 565: return "DATALINK";
        case 520: return "ASSOCNETWORK";
        case 521: return "ASSOCACTION";
        case 522: return "ASSOCARRAYACTIONBODY";
        case 523: return "ASSOCVERTEXACTIONPARAM";
        case 524: return "ASSOCDEPENDENCY";
        case 529: return "ASSOCGEOMDEPENDENCY";
        case 540: return "ASSOCPERSSUBENTMANAGER";
        case 542: return "RASTERVARIABLES";
        case 543: return "IMAGEDEF";
        case 544: return "PDFDEFINITION";
        case 567: return "MLEADEROBJECTCONTEXTDATA";
        case 533: return "DATATABLE";
        case 518: return "DIMASSOC";
        case 517: return "SORTENTSTABLE";
        case 551: return "TCH_DBCONFIG";
        case 0x47: return "LONG_TRANSACTION";
        case 499: return "ACAD_PROXY_OBJECT";
        default: return {};
    }
}

}
