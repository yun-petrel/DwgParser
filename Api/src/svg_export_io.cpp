#include <algorithm>
#include <iomanip>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dwg/core/io/atomic_write.hpp"
#include "svg_export_internal.hpp"

namespace dwg::api {
namespace svg_internal {

bool WriteTextAtomically(const std::string& path, std::string_view content) {
    return dwg::core::io::WriteText(path, content);
}

std::string HexCode(std::int16_t code) {
    std::ostringstream os;
    os << "0x" << std::hex << std::uppercase << std::setw(2) << std::setfill('0')
       << static_cast<unsigned int>(static_cast<std::uint16_t>(code));
    return os.str();
}

}

std::string FormatTypeDistribution(const Database& db) {

    std::map<std::int16_t, std::size_t> counts;
    for (const auto& f : db.Frames()) {
        if (!f.from_rescan) ++counts[f.type_code];
    }

    std::vector<std::pair<std::int16_t, std::size_t>> rows(counts.begin(), counts.end());
    std::stable_sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) {
        if (a.second != b.second) return a.second > b.second;
        return a.first < b.first;
    });

    std::ostringstream os;
    os << "\n对象类型分布（★=已支持解码）:\n";
    os << std::string(72, '-') << '\n';
    os << "（≥500 为 per-file 变体类，名取本档 CLASSES 节；未登记类落 Unknown(0x…)，"
          "类型码与计数与 C# 逐值对拍）\n";
    for (const auto& [code, count] : rows) {
        std::string name(db.ObjectTypeName(code));
        os << "  " << svg_internal::HexCode(code) << ' ' << std::left << std::setw(16)
           << std::setfill(' ') << name << " x" << count << '\n';
    }
    return os.str();
}

std::string FormatParseRate(std::size_t seen, std::size_t decoded, std::size_t non_entity,
                            std::size_t rejected, std::size_t dropped) {
    std::ostringstream os;
    os << "解析率  : ";
    if (seen == 0) {
        os << "n/a（无走查帧）\n";
        return os.str();
    }
    const double decoded_rate = 100.0 * static_cast<double>(decoded) / static_cast<double>(seen);
    const double true_rate =
        100.0 * static_cast<double>(decoded + non_entity) / static_cast<double>(seen);
    os << "已解码 " << decoded << '/' << seen << " = " << std::fixed << std::setprecision(2)
       << decoded_rate << "%；并入非实体对象 = " << true_rate << "%（非实体 " << non_entity
       << " / 拒帧 " << rejected << " / 补扫丢弃 " << dropped << "）\n";
    return os.str();
}

}
