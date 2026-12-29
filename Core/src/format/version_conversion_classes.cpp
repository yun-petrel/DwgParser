#include "version_conversion_internal.hpp"

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/format/class_table.hpp"

namespace dwg::core::version_conversion_detail {

std::vector<format::ClassRecord> ExtractClassRecords(const Canonical& doc) {
    for (const auto& s : doc.sections) {
        if (s.name != "AcDb:Classes") continue;
        const auto table = format::ClassTable::Parse(s.content, doc.source);
        return table.Records();
    }
    return {};
}

std::map<std::int16_t, std::int16_t> BuildClassRekeyMap(
    const std::vector<format::ClassRecord>& records, DwgVersion source, DwgVersion target) {
    std::map<std::int16_t, std::int16_t> map;
    if (records.empty()) return map;
    if (source == DwgVersion::kAc1015 && IsR2004Plus(target)) {
        for (const auto& r : records) {
            const std::int16_t fixed = format::ClassFixedCodeOf(r.dxf_name);
            if (fixed > 0) map.emplace(r.number, fixed);
        }
    } else if (source >= DwgVersion::kAc1018 && target == DwgVersion::kAc1015) {
        for (const auto& r : records) {
            const std::int16_t fixed = format::ClassFixedCodeOf(r.dxf_name);
            if (fixed <= 0 || fixed == 0x4D || fixed == 0x4E) continue;
            map.emplace(fixed, r.number);
        }
    }
    return map;
}

void ReencodeClassesSection(Canonical& doc, DwgVersion target,
                            std::vector<format::ClassRecord> records,
                            ConvertStats& stats) {
    for (auto& s : doc.sections) {
        if (s.name != "AcDb:Classes") continue;
        if (records.empty()) {
            stats.notes.push_back("Classes 节解析失败，按源字节搬运（类号重键随之停用）");
            return;
        }

        if (target == DwgVersion::kAc1018) {
            int zombied = 0;
            for (auto& r : records) {
                if (r.proxy_flag == static_cast<std::int16_t>(-32768)) {
                    r.proxy_flag = 0;
                    ++zombied;
                }
            }
            if (zombied > 0) {
                stats.notes.push_back("Classes：归一 " + std::to_string(zombied) +
                                      " 枚 0x8000 僵尸类声明（R2000 方言 → R2004 pf=0）");
            }
        }

        if (doc.source == DwgVersion::kAc1015 && IsR2004Plus(target)) {
            int stripped = 0;
            while (!records.empty() &&
                   format::ClassFixedCodeOf(records.back().dxf_name) > 0) {
                records.pop_back();
                ++stripped;
            }
            if (stripped > 0) {
                stats.notes.push_back("Classes：尾部剔除 " + std::to_string(stripped) +
                                      " 枚走固定码的类（R2004+ 不登记）");
            }
        }
        const std::size_t old_size = s.content.size();
        s.content = format::EncodeClassesSection(records, target);
        ++stats.sections_reencoded;
        stats.notes.push_back("Classes 节已按目标档版式重编码 " +
                              std::to_string(records.size()) + " 类（" +
                              std::to_string(old_size) + " → " +
                              std::to_string(s.content.size()) + " 字节）");
        return;
    }
    stats.notes.push_back("源无 AcDb:Classes 节，类表重编码/类号重键均停用");
}

}
