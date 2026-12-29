#include "dwg/core/compression/chunk_locator.hpp"

#include <algorithm>
#include <array>
#include <string_view>

#include "dwg/core/compression/rs_decoder.hpp"

namespace dwg::core::compression {
namespace {

constexpr std::array<std::string_view, 13> kMarkers{
    "AcDb:Header",  "AcDb:Classes",     "AcDb:Handles",    "AcDb:Objects",
    "AcDb:AcDbObjects", "AcDb:ObjFreeSpace", "AcDb:Template", "AcDb:AuxHeader",
    "AcDb:AppInfo", "AcDb:Preview",     "AcDb:FileDepList", "AcDb:RevHistory",
    "AcDb:SummaryInfo",
};

constexpr std::size_t kProbeMaxLength = 256 * 1024;
constexpr std::size_t kMinDecodeLength = 32;

constexpr std::size_t kMarkerScanLimit = 64 * 1024;

}

int CountSectionMarkers(std::span<const std::uint8_t> data) {
    const std::size_t n = std::min(data.size(), kMarkerScanLimit);
    const std::string_view text(reinterpret_cast<const char*>(data.data()), n);
    int count = 0;
    for (const auto m : kMarkers)
        if (text.find(m) != std::string_view::npos) ++count;
    return count;
}

std::vector<LocatedChunk> FindSystemChunks(std::span<const std::uint8_t> file) {
    std::vector<LocatedChunk> results;
    const std::size_t limit = std::min<std::size_t>(file.size(), 8 * 1024 * 1024);

    constexpr std::size_t kWorkBudget = 48 * 1024 * 1024;
    std::size_t work_done = 0;

    for (std::size_t off = 0x40; off + kMinDecodeLength < limit; ++off) {
        if (work_done > kWorkBudget) break;

        if (file[off] >= 0x20) continue;

        auto decoded = DecodeLenient(file.subspan(off), kProbeMaxLength);
        work_done += decoded.size() + 64;
        if (decoded.size() < kMinDecodeLength) continue;

        const std::size_t decoded_size = decoded.size();
        const int matches = CountSectionMarkers(decoded);
        if (matches > 0) {
            LocatedChunk c;
            c.offset = off;
            c.decoded = std::move(decoded);
            c.matched_names = matches;
            results.push_back(std::move(c));
        }

        if (decoded_size > 64) off += std::max<std::size_t>(16, decoded_size / 8);
    }

    std::sort(results.begin(), results.end(), [](const LocatedChunk& a, const LocatedChunk& b) {
        return a.matched_names > b.matched_names;
    });
    if (results.size() > 24) results.resize(24);
    return results;
}

}
