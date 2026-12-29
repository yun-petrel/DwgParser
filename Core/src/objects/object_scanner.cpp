#include "dwg/core/objects/object_scanner.hpp"

#include <algorithm>
#include <unordered_map>
#include <utility>

namespace dwg::core {
namespace {

bool IsWordChar(std::uint8_t b) {
    return (b >= 'A' && b <= 'Z') || (b >= 'a' && b <= 'z') || (b >= '0' && b <= '9') ||
           b == '_';
}

bool IsUpperWordChar(std::uint8_t b) {
    return (b >= 'A' && b <= 'Z') || (b >= '0' && b <= '9') || b == '_';
}

constexpr std::size_t kNpos = static_cast<std::size_t>(-1);

std::size_t MatchLiteral(std::span<const std::uint8_t> data, std::size_t pos,
                         std::string_view lit) {
    if (pos + lit.size() > data.size()) return kNpos;
    for (std::size_t k = 0; k < lit.size(); ++k)
        if (data[pos + k] != static_cast<std::uint8_t>(lit[k])) return kNpos;
    return pos + lit.size();
}

std::size_t MatchWordRun(std::span<const std::uint8_t> data, std::size_t start,
                         bool (*pred)(std::uint8_t), int min_run, int max_run) {
    std::size_t end = start;
    int n = 0;
    while (end < data.size() && n < max_run && pred(data[end])) {
        ++end;
        ++n;
    }
    if (n < min_run) return kNpos;
    return end;
}

void CountInto(std::span<const std::uint8_t> data, std::string_view head, int min_run,
               int max_run, bool (*pred)(std::uint8_t),
               std::unordered_map<std::string, int>& counts,
               std::vector<const std::string*>& order) {
    std::size_t i = 0;
    while (i < data.size()) {
        const std::size_t after_head = MatchLiteral(data, i, head);
        if (after_head == kNpos) {
            ++i;
            continue;
        }
        const std::size_t end = MatchWordRun(data, after_head, pred, min_run, max_run);
        if (end == kNpos) {

            ++i;
            continue;
        }
        std::string name(head);
        name.append(reinterpret_cast<const char*>(data.data() + after_head),
                    end - after_head);
        const auto [it, inserted] = counts.try_emplace(std::move(name), 1);
        if (!inserted) it->second += 1;
        if (inserted) order.push_back(&it->first);
        i = end;
    }
}

}

std::vector<ClassOccurrence> ObjectScanner::ScanClasses(std::span<const std::uint8_t> data) {
    std::unordered_map<std::string, int> counts;
    std::vector<const std::string*> order;
    CountInto(data, "AcDb", 2, 40, IsWordChar, counts, order);
    CountInto(data, "ACAD_", 2, 32, IsUpperWordChar, counts, order);

    std::vector<ClassOccurrence> out;
    out.reserve(order.size());
    for (const auto* name : order) out.push_back(ClassOccurrence{*name, counts.at(*name)});
    std::stable_sort(out.begin(), out.end(),
                     [](const ClassOccurrence& a, const ClassOccurrence& b) {
                         return a.count > b.count;
                     });
    return out;
}

}
