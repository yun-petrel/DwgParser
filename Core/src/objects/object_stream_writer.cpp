#include "dwg/core/objects/object_stream_writer.hpp"

#include <algorithm>

#include "dwg/core/compression/crc.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"

namespace dwg::core::objects {
namespace {

bool TryReadMs(std::span<const std::uint8_t> data, std::size_t pos,
               std::size_t& consumed, std::uint32_t& value) {
    std::uint32_t result = 0;
    std::size_t p = pos;
    for (int shift = 0; shift <= 15; shift += 15) {
        if (p + 2 > data.size()) return false;
        const std::uint16_t w =
            static_cast<std::uint16_t>(data[p] | (data[p + 1] << 8));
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

bool TryReadUmc(std::span<const std::uint8_t> data, std::size_t pos,
                std::size_t& consumed, std::uint64_t& value) {
    std::uint64_t result = 0;
    std::size_t p = pos;
    for (int shift = 0; shift < 64; shift += 7) {
        if (p >= data.size()) return false;
        const std::uint8_t b = data[p++];
        result |= static_cast<std::uint64_t>(b & 0x7F) << shift;
        if ((b & 0x80) == 0) {
            value = result;
            consumed = p - pos;
            return true;
        }
    }
    value = result;
    consumed = p - pos;
    return true;
}

bool TryFrameEnd(std::span<const std::uint8_t> data, std::size_t off,
                 bool r2010_plus, std::size_t& end) {
    std::size_t ms_len = 0;
    std::uint32_t size = 0;
    if (!TryReadMs(data, off, ms_len, size) || size == 0) return false;
    if (r2010_plus) {
        std::size_t umc_len = 0;
        std::uint64_t umc = 0;
        if (!TryReadUmc(data, off + ms_len, umc_len, umc)) return false;
        end = off + ms_len + umc_len + size + 2;
    } else {
        end = off + ms_len + size + 2;
    }
    return end > off && end <= data.size();
}

}

std::optional<std::vector<std::uint8_t>> ObjectStreamWriter::Rebuild(
    std::span<const std::uint8_t> data, std::vector<std::uint32_t> frame_starts,
    DwgVersion version, Diagnostics& diags, Stats* stats) {
    if (data.empty()) return std::nullopt;
    const bool r2010_plus = IsR2010Plus(version);

    std::sort(frame_starts.begin(), frame_starts.end());
    frame_starts.erase(std::unique(frame_starts.begin(), frame_starts.end()),
                       frame_starts.end());

    struct FrameSpan {
        std::size_t start = 0;
        std::size_t end = 0;
    };
    std::vector<FrameSpan> frames;
    frames.reserve(frame_starts.size());
    int rejected = 0;
    for (const auto off : frame_starts) {

        if (off == 0 || static_cast<std::uint64_t>(off) + 2 >= data.size()) {
            ++rejected;
            continue;
        }
        std::size_t end = 0;
        if (!TryFrameEnd(data, off, r2010_plus, end)) {
            ++rejected;
            continue;
        }
        if (!frames.empty() && off < frames.back().end) {
            continue;
        }
        frames.push_back({off, end});
    }
    if (stats != nullptr) stats->rejected_starts = rejected;

    io::BitWriter writer;
    std::size_t cursor = 0;
    int crc_mismatch = 0;

    for (const auto& frame : frames) {

        writer.WriteRawBytes(data.subspan(cursor, frame.start - cursor));

        std::size_t ms_len = 0;
        std::uint32_t size = 0;
        (void)TryReadMs(data, frame.start, ms_len, size);
        std::size_t pos = frame.start + ms_len;
        std::uint64_t umc = 0;
        std::size_t umc_len = 0;
        if (r2010_plus) {
            (void)TryReadUmc(data, pos, umc_len, umc);
            pos += umc_len;
        }
        io::BitReader reader(data, pos);
        const std::int16_t type = r2010_plus ? reader.ReadBOT() : reader.ReadBS();
        const std::int64_t type_end_bit = reader.BitPosition();
        const std::size_t crc_pos = frame.end - 2;

        const std::size_t frame_out_start = writer.BytePosition();
        writer.WriteMS(size);
        if (r2010_plus) writer.WriteUMC(umc);
        if (r2010_plus) {
            writer.WriteBOT(type);
        } else {
            writer.WriteBS(type);
        }

        writer.CopyBits(reader, static_cast<std::int64_t>(crc_pos) * 8 - type_end_bit);
        writer.AlignByte();

        writer.WriteCrc16DwgFrom(frame_out_start);

        if (frame.end >= frame.start + 2 && frame.end <= data.size()) {
            const std::span<const std::uint8_t> src_body =
                data.subspan(frame.start, frame.end - 2 - frame.start);
            const std::uint16_t stored = static_cast<std::uint16_t>(
                data[frame.end - 2] | (data[frame.end - 1] << 8));
            const std::uint16_t computed = ComputeCrc16Dwg(src_body);
            if (stored != computed) ++crc_mismatch;
        }

        cursor = frame.end;
    }
    if (stats != nullptr) {
        stats->frames = static_cast<int>(frames.size());
        stats->crc_mismatch = crc_mismatch;
    }

    writer.WriteRawBytes(data.subspan(cursor));
    if (crc_mismatch > 0) {
        diags.Info("对象流重编码: " + std::to_string(crc_mismatch) + " 帧源 CRC 与重算值不一致");
    }
    return writer.Take();
}

}
