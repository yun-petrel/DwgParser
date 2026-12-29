#include "dwg/core/objects/object_stream_emitter.hpp"

#include <limits>
#include <set>
#include <string>

#include "dwg/core/io/bit_reader.hpp"

namespace dwg::core::objects {
namespace {

bool TryReadMs(std::span<const std::uint8_t> data, std::size_t pos, std::size_t& consumed,
               std::uint32_t& value) {
    std::uint32_t result = 0;
    std::size_t p = pos;
    for (int shift = 0; shift <= 15; shift += 15) {
        if (p + 2 > data.size()) return false;
        const std::uint16_t w = static_cast<std::uint16_t>(data[p] | (data[p + 1] << 8));
        p += 2;
        if ((w & 0x8000) == 0) {
            result |= static_cast<std::uint32_t>(w) << shift;
            value = result;
            consumed = p - pos;
            return true;
        }
        result |= static_cast<std::uint32_t>(w & 0x7FFF) << shift;
    }
    value = result;
    consumed = p - pos;
    return true;
}

bool TryUmcLength(std::span<const std::uint8_t> data, std::size_t pos, std::size_t& consumed) {
    try {
        io::BitReader br(data, pos);
        (void)br.ReadUMC();
        consumed = br.BytePosition() - pos;
        return true;
    } catch (const io::BitStreamError&) {
        return false;
    }
}

}

std::optional<EmittedObjectStream> ObjectStreamEmitter::Emit(
    std::span<const ObjectStreamFrame> frames, DwgVersion version, Diagnostics& diags) {
    EmittedObjectStream out;
    std::set<std::uint64_t> seen;
    std::size_t total = 0;
    for (const auto& frame : frames) {
        if (frame.bytes.empty()) {
            diags.Warn("对象流组装: 帧为空（h=0x" + std::to_string(frame.handle) + "）");
            return std::nullopt;
        }
        if (frame.handle == 0) {
            diags.Warn("对象流组装: 句柄为 0（句柄域保留值）");
            return std::nullopt;
        }
        if (!seen.insert(frame.handle).second) {
            diags.Warn("对象流组装: 句柄重复（0x" + std::to_string(frame.handle) + "）");
            return std::nullopt;
        }

        std::size_t ms_len = 0;
        std::uint32_t ms_size = 0;
        if (!TryReadMs(frame.bytes, 0, ms_len, ms_size) || ms_size == 0) {
            diags.Warn("对象流组装: MS 不可读（h=0x" + std::to_string(frame.handle) + "）");
            return std::nullopt;
        }
        std::size_t umc_len = 0;
        if (IsR2010Plus(version) && !TryUmcLength(frame.bytes, ms_len, umc_len)) {
            diags.Warn("对象流组装: UMC 不可读（h=0x" + std::to_string(frame.handle) + "）");
            return std::nullopt;
        }
        const std::uint64_t expected = static_cast<std::uint64_t>(ms_len) + umc_len + ms_size + 2;
        if (expected != frame.bytes.size()) {
            diags.Warn("对象流组装: 帧长与 MS 声明不符（h=0x" + std::to_string(frame.handle) +
                       "，MS 声明=" + std::to_string(expected) + " 实际=" +
                       std::to_string(frame.bytes.size()) + "）");
            return std::nullopt;
        }

        if (total > std::numeric_limits<std::uint32_t>::max()) {
            diags.Warn("对象流组装: 流长越过 32 位偏移域");
            return std::nullopt;
        }
        out.handle_offsets.emplace_back(frame.handle, static_cast<std::uint32_t>(total));
        out.bytes.insert(out.bytes.end(), frame.bytes.begin(), frame.bytes.end());
        total += frame.bytes.size();
    }
    return out;
}

}
