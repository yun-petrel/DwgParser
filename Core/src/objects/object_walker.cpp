#include "dwg/core/objects/object_walker.hpp"

#include <algorithm>
#include <string>

#include "dwg/core/io/bit_reader.hpp"

namespace dwg::core::objects {
namespace {

std::string HexHandle(std::uint64_t v) {
    if (v == 0) return "0";
    std::string s;
    for (; v != 0; v >>= 4) s.push_back("0123456789ABCDEF"[v & 0xF]);
    std::reverse(s.begin(), s.end());
    return s;
}

std::uint32_t ReadMsRaw(std::span<const std::uint8_t> data, std::size_t& pos) {
    std::uint32_t result = 0;
    for (int shift = 0; shift <= 15; shift += 15) {
        if (pos + 2 > data.size()) throw io::BitStreamError("MS: 读到流末");
        const std::uint16_t w = static_cast<std::uint16_t>(data[pos] | (data[pos + 1] << 8));
        pos += 2;
        if ((w & 0x8000) == 0) {
            result |= static_cast<std::uint32_t>(w) << shift;
            return result;
        }
        result |= static_cast<std::uint32_t>(w & 0x7FFF) << shift;
    }
    return result;
}

}

WalkResult WalkObjects(std::span<const std::uint8_t> data,
                       const std::vector<std::pair<std::uint64_t, std::uint32_t>>& map,
                       DwgVersion version, Diagnostics& diags) {
    WalkResult result;
    result.frames.reserve(map.size());

    const bool r2010_plus = IsR2010Plus(version);

    for (const auto& [handle, offset] : map) {

        if (offset == 0 || static_cast<std::uint64_t>(offset) + 2 >= data.size()) continue;

        ++result.stats.objects_seen;

        try {
            std::size_t pos = offset;
            const std::uint32_t size = ReadMsRaw(data, pos);
            if (size == 0) {

                continue;
            }

            std::size_t frame_end = 0;
            if (r2010_plus) {
                std::size_t probe = pos;

                for (int shift = 0; shift <= 49; shift += 7) {
                    if (probe >= data.size()) break;
                    const std::uint8_t b = data[probe++];
                    if ((b & 0x80) == 0) break;
                }
                frame_end = probe + size + 2;
            } else {
                frame_end = pos + size + 2;
            }

            if (frame_end < 2 || frame_end - 2 > data.size()) continue;
            const std::size_t obj_end = frame_end - 2;
            if (obj_end <= pos) {

                continue;
            }

            ObjectFrame frame;
            frame.SetHandle(handle);
            frame.SetMsStart(static_cast<std::uint32_t>(offset));
            frame.SetBodyStart(static_cast<std::uint32_t>(pos));
            frame.SetBodyEnd(static_cast<std::uint32_t>(obj_end));

            io::BitReader br(data, pos);
            if (r2010_plus) (void)br.ReadUMC();
            const std::int16_t type = r2010_plus ? br.ReadBOT() : br.ReadBS();
            frame.SetTypeCode(type);
            frame.SetTypeEndBit(br.BitPosition());
            frame.SetDataEndBit(static_cast<std::int64_t>(obj_end) * 8);

            result.frames.push_back(frame);

            ++result.stats.frames;
        } catch (const io::BitStreamError& ex) {

            ++result.stats.errors;
            if (result.stats.errors == 1) {
                diags.Warn("对象走查: 首个失败帧 h=0x" + HexHandle(handle) +
                           " 在偏移 " + std::to_string(offset) + " —— " + ex.what());
            }
        }
    }

    if (result.stats.errors > 0) {
        diags.Info("对象走查: " + std::to_string(result.stats.errors) + " 帧解析失败");
    }
    return result;
}

}
