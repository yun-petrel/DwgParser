#include "dwg/core/objects/object_rescan.hpp"

#include <algorithm>

#include "dwg/core/compression/crc.hpp"
#include "dwg/core/io/bit_reader.hpp"

namespace dwg::core::objects {
namespace {

bool TryReadMs(std::span<const std::uint8_t> data, std::size_t pos, std::size_t& consumed,
               std::uint32_t& out) {
    std::uint32_t result = 0;
    std::size_t p = pos;
    for (int shift = 0; shift <= 15; shift += 15) {
        if (p + 2 > data.size()) return false;
        const std::uint16_t w = static_cast<std::uint16_t>(data[p] | (data[p + 1] << 8));
        p += 2;
        if ((w & 0x8000) == 0) {
            result |= static_cast<std::uint32_t>(w) << shift;
            out = result;
            consumed = p - pos;
            return true;
        }
        result |= static_cast<std::uint32_t>(w & 0x7FFF) << shift;
    }
    out = result;
    consumed = p - pos;
    return true;
}

bool FrameEndRaw(std::span<const std::uint8_t> data, std::size_t off, bool r2010_plus,
                 std::size_t& out, std::size_t* ms_end = nullptr) {
    std::size_t consumed = 0;
    std::uint32_t size = 0;
    if (!TryReadMs(data, off, consumed, size)) return false;
    if (size == 0) return false;
    if (ms_end != nullptr) *ms_end = off + consumed;

    if (r2010_plus) {

        std::size_t probe = off + consumed;
        for (int shift = 0; shift <= 49; shift += 7) {
            if (probe >= data.size()) return false;
            const std::uint8_t b = data[probe++];
            if ((b & 0x80) == 0) break;
        }
        out = probe + size + 2;
    } else {
        out = off + consumed + size + 2;
    }

    if (out < off || out > data.size()) return false;
    return true;
}

}

RescanResult RescanUnmappedObjects(std::span<const std::uint8_t> data, DwgVersion version,
                                   const std::set<std::uint32_t>& seen_offsets,
                                   Diagnostics& diags) {
    RescanResult result;
    if (seen_offsets.empty() || data.empty()) return result;

    const bool r2010_plus = IsR2010Plus(version);

    std::vector<std::pair<std::size_t, std::size_t>> covered;
    covered.reserve(seen_offsets.size());
    for (const auto off : seen_offsets) {
        std::size_t end = 0;
        if (FrameEndRaw(data, off, r2010_plus, end)) covered.emplace_back(off, end);
    }
    std::sort(covered.begin(), covered.end());

    constexpr std::size_t kBufStart = 4;
    std::vector<std::pair<std::size_t, std::size_t>> gaps;
    if (!covered.empty()) {
        if (kBufStart < covered.front().first)
            gaps.emplace_back(kBufStart, covered.front().first);
        for (std::size_t i = 0; i + 1 < covered.size(); ++i) {
            const auto gap_start = covered[i].second;
            const auto gap_end = covered[i + 1].first;
            if (gap_start < gap_end) gaps.emplace_back(gap_start, gap_end);
        }
        if (covered.back().second < data.size())
            gaps.emplace_back(covered.back().second, data.size());
    }
    if (gaps.empty()) return result;

    constexpr std::size_t kMaxFrameBytes = 0x100000;
    std::int64_t crc_budget = 256ll * 1024 * 1024;

    for (const auto& [gap_start, gap_end] : gaps) {
        std::size_t pos = gap_start;
        while (pos + 4 < gap_end) {
            std::size_t frame_end = 0;
            std::size_t ms_end = 0;
            if (!FrameEndRaw(data, pos, r2010_plus, frame_end, &ms_end) ||
                frame_end > gap_end) {
                ++pos;
                continue;
            }
            const std::size_t crc_pos = frame_end - 2;
            if (crc_pos + 2 > data.size()) {
                ++pos;
                continue;
            }
            if (frame_end - pos > kMaxFrameBytes) {
                ++pos;
                continue;
            }
            crc_budget -= static_cast<std::int64_t>(crc_pos - pos);
            if (crc_budget < 0) {
                diags.Info("补扫: CRC 预算耗尽，余下空隙不再试探");
                return result;
            }

            const std::uint16_t stored = static_cast<std::uint16_t>(
                data[crc_pos] | (data[crc_pos + 1] << 8));
            const std::uint16_t computed =
                ComputeCrc16Dwg(data.subspan(pos, crc_pos - pos));
            if (stored != computed) {
                ++pos;
                continue;
            }

            if (seen_offsets.count(static_cast<std::uint32_t>(pos)) != 0) {
                pos = frame_end;
                continue;
            }

            ObjectFrame frame;
            frame.SetHandle(0);

            frame.SetMsStart(static_cast<std::uint32_t>(pos));
            frame.SetBodyStart(static_cast<std::uint32_t>(ms_end));
            frame.SetBodyEnd(static_cast<std::uint32_t>(crc_pos));

            try {
                io::BitReader br(data, ms_end);
                if (r2010_plus) (void)br.ReadUMC();
                const std::int16_t type = r2010_plus ? br.ReadBOT() : br.ReadBS();
                frame.SetTypeCode(type);
                frame.SetTypeEndBit(br.BitPosition());
                frame.SetDataEndBit(static_cast<std::int64_t>(crc_pos) * 8);
                result.frames.push_back(frame);

                result.objects_seen++;
            } catch (const io::BitStreamError&) {

            }
            pos = frame_end;
        }
    }

    if (!result.frames.empty()) {
        diags.Info("补扫: 从空隙捡回 " + std::to_string(result.frames.size()) + " 枚帧");
    }
    return result;
}

}
