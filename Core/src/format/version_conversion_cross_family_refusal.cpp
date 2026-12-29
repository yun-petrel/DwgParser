#include "version_conversion_internal.hpp"

#include <algorithm>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace dwg::core::version_conversion_detail {

namespace {

std::string HexHandle(std::uint64_t v) {
    std::string s;
    for (; v != 0; v >>= 4) s.push_back("0123456789ABCDEF"[v & 0xF]);
    std::reverse(s.begin(), s.end());
    return s.empty() ? std::string("0") : s;
}

}

std::string BuildCrossFamilyRefusalMessage(
    const std::map<std::int16_t, int>& carried_by_type,
    const std::map<std::int16_t, std::vector<std::uint64_t>>& handles_by_type,
    DwgVersion source, DwgVersion target, const format::ClassTable& classes,
    int* total_out) {

    constexpr std::size_t kMaxHandlesPerType = 6;
    std::string list;
    int total = 0;
    for (const auto& [code, count] : carried_by_type) {
        total += count;
        if (!list.empty()) list += "、";
        const std::string name(classes.NameOf(code));
        list += name.empty() ? ("Unknown(0x" + HexHandle(static_cast<std::uint64_t>(code)) + ")")
                             : name;
        list += "×" + std::to_string(count);
        const auto hit = handles_by_type.find(code);
        if (hit == handles_by_type.end() || hit->second.empty()) continue;
        list += "（h=";
        for (std::size_t i = 0; i < hit->second.size() && i < kMaxHandlesPerType; ++i)
            list += (i ? ",0x" : "0x") + HexHandle(hit->second[i]);
        if (count > static_cast<int>(hit->second.size())) list += ",…";
        list += "）";
    }
    if (total_out != nullptr) *total_out = total;

    return "跨版本转换：目标档仍有 " + std::to_string(total) +
           " 帧跨帧头族原样搬运（" + list + "）——" + std::string(GetVersionName(source)) +
           " → " + std::string(GetVersionName(target)) +
           "：BOT↔BS 原语不同，目标档会读成伪码/Unknown 并丢对象"
           "（AutoCAD AUDIT 实证 deleted>0），整份具名拒（不落半写）";
}

}
