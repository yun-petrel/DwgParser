#include "dwg/core/compression/literal_scanner.hpp"

namespace dwg::core {
namespace {

void Flush(std::vector<LiteralHit>& hits, std::string& sb, std::int64_t& start) {
    if (!sb.empty() && start >= 0) hits.push_back(LiteralHit{start, sb});
    sb.clear();
    start = -1;
}

}

std::vector<LiteralHit> LiteralScanner::Scan(std::span<const std::uint8_t> data,
                                             int min_length) {
    std::vector<LiteralHit> hits;
    std::string sb;
    std::int64_t start = -1;

    std::size_t i = 0;
    while (i < data.size()) {
        const int ctrl = data[i];

        if (ctrl >= 0x01 && ctrl <= 0x0F &&
            i + 1 + static_cast<std::size_t>(ctrl) + 3 <= data.size()) {
            const std::size_t lit_start = i + 1;
            const int lit_len = ctrl + 3;

            int ascii = 0;
            for (int k = 0; k < lit_len; ++k) {
                const std::uint8_t b = data[lit_start + static_cast<std::size_t>(k)];
                if (b >= 0x20 && b <= 0x7E) ++ascii;
            }

            if (lit_len >= min_length && ascii == lit_len) {
                if (start < 0) start = static_cast<std::int64_t>(i);
                sb.append(reinterpret_cast<const char*>(data.data() + lit_start),
                          static_cast<std::size_t>(lit_len));
                i = lit_start + static_cast<std::size_t>(lit_len);
                continue;
            }
        }
        Flush(hits, sb, start);
        ++i;
    }
    Flush(hits, sb, start);
    return hits;
}

}
