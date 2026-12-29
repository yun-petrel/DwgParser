#include "dwg/core/objects/sat_v1_writer.hpp"

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

namespace dwg::core::objects::sat_v1 {
namespace {
constexpr std::size_t kMaxBlockBytes = 4096;
}

std::vector<std::uint8_t> Obfuscate(std::string_view sat_text) {
    std::vector<std::uint8_t> out;
    out.reserve(sat_text.size());
    for (const char ch : sat_text) {
        const auto b = static_cast<std::uint8_t>(ch);
        out.push_back(b <= 32 ? b : static_cast<std::uint8_t>(159 - b));
    }
    return out;
}

bool WriteBlocks(io::BitWriter& w, std::string_view sat_text, std::string* why) {
    if (sat_text.empty()) {
        if (why != nullptr) *why = "SAT v1 文本为空";
        return false;
    }
    const auto bytes = Obfuscate(sat_text);

    std::vector<std::pair<std::size_t, std::size_t>> chunks;
    for (std::size_t off = 0; off < bytes.size(); off += kMaxBlockBytes) {
        const std::size_t n = std::min(kMaxBlockBytes, bytes.size() - off);
        chunks.emplace_back(off, n);
    }
    for (const auto& [off, n] : chunks) {
        w.WriteBL(static_cast<std::uint32_t>(n));
        for (std::size_t i = 0; i < n; ++i) w.WriteRC(bytes[off + i]);
    }
    w.WriteBL(0);
    return true;
}

}
