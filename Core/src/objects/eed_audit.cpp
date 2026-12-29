#include "dwg/core/objects/eed_audit.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <utility>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/objects/reader/entity_reader.hpp"

namespace dwg::core::objects {
namespace {

constexpr std::int16_t kWireMText = 0x2C;
constexpr std::string_view kColumnInfoMarker = "ACAD_MTEXT_COLUMN_INFO";

struct EedChunkRef {
    std::int64_t prefix_bit = 0;
    std::int64_t payload_bit = 0;
    std::int16_t size = 0;
};

struct EedWalk {
    bool ok = false;
    std::string reason;
    std::vector<EedChunkRef> chunks;
};

int PrefixAt(std::span<const std::uint8_t> data, std::int64_t bit) {
    const auto byte_index = static_cast<std::size_t>(bit >> 3);
    const int shift = 6 - static_cast<int>(bit & 7);
    if (bit < 0 || byte_index >= data.size() || shift < 0 || shift > 6) return -1;
    return (data[byte_index] >> shift) & 3;
}

std::vector<std::uint8_t> ShiftedBytes(std::span<const std::uint8_t> data,
                                       std::int64_t bit, std::size_t n) {
    std::vector<std::uint8_t> out(n);
    for (std::size_t i = 0; i < n; ++i) {
        const std::int64_t first = bit + static_cast<std::int64_t>(i) * 8;
        const auto byte_index = static_cast<std::size_t>(first >> 3);
        const int off = static_cast<int>(first & 7);
        if (byte_index >= data.size()) break;
        std::uint8_t b = static_cast<std::uint8_t>(data[byte_index] << off);
        if (off > 0 && byte_index + 1 < data.size())
            b |= static_cast<std::uint8_t>(data[byte_index + 1] >> (8 - off));
        out[i] = b;
    }
    return out;
}

bool Contains(std::span<const std::uint8_t> hay, const std::vector<std::uint8_t>& needle) {
    if (needle.empty() || hay.size() < needle.size()) return false;
    for (std::size_t i = 0; i + needle.size() <= hay.size(); ++i)
        if (std::memcmp(hay.data() + i, needle.data(), needle.size()) == 0) return true;
    return false;
}

bool HasColumnInfoMarker(std::span<const std::uint8_t> payload) {
    if (payload.empty()) return false;
    const std::vector<std::uint8_t> ascii(kColumnInfoMarker.begin(), kColumnInfoMarker.end());
    std::vector<std::uint8_t> utf16;
    utf16.reserve(kColumnInfoMarker.size() * 2);
    for (const char c : kColumnInfoMarker) {
        utf16.push_back(static_cast<std::uint8_t>(c));
        utf16.push_back(0);
    }
    return Contains(payload, ascii) || Contains(payload, utf16);
}

std::string HexHandle(std::uint64_t h) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%llX", static_cast<unsigned long long>(h));
    return buf;
}

std::string HexCode(std::int16_t v) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "0x%X", static_cast<unsigned>(static_cast<std::uint16_t>(v)));
    return buf;
}

EedWalk WalkEedChain(std::span<const std::uint8_t> data, std::int64_t eed_start_bit,
                     std::int64_t frame_end_bit) {
    EedWalk w;
    io::BitReader br(data, 0);
    br.SetPosition(static_cast<std::size_t>(eed_start_bit >> 3),
                   static_cast<int>(eed_start_bit & 7));

    try {
        for (int guard = 0; guard < 4096; ++guard) {
            const std::int64_t at = br.BitPosition();
            const std::int16_t size = br.ReadBS();
            if (size < 0) {
                w.reason = "size<0 @" + std::to_string(at) +
                           "（BB=00 的裸短 ≥0x8000，或有符号读 BB=01 的 8 位长度）";
                return w;
            }
            if (size == 0) {
                w.ok = true;
                return w;
            }
            br.ReadHandle();
            const std::int64_t payload_bit = br.BitPosition();
            const std::int64_t payload_end = payload_bit + static_cast<std::int64_t>(size) * 8;
            if (payload_end > frame_end_bit) {
                w.reason = "size=" + std::to_string(size) + " @" + std::to_string(at) +
                           " 越帧尾 " + std::to_string(frame_end_bit);
                return w;
            }
            if (payload_end > static_cast<std::int64_t>(data.size()) * 8) {
                w.reason = "size=" + std::to_string(size) + " @" + std::to_string(at) +
                           " 越缓冲区尾 " + std::to_string(static_cast<std::int64_t>(data.size()) * 8);
                return w;
            }
            for (std::int16_t i = 0; i < size && !br.EndOfStream(); ++i) (void)br.ReadRC();
            if (br.EndOfStream()) {
                w.reason = "载荷越流尾 @" + std::to_string(at) + " size=" + std::to_string(size);
                return w;
            }
            w.chunks.push_back(EedChunkRef{at, payload_bit, size});
        }
        w.reason = "4096 段未见终止符";
        return w;
    } catch (const io::BitStreamError&) {

        w.reason = "越缓冲区尾 @" + std::to_string(br.BitPosition());
        return w;
    }
}

}

EedAuditResult EedAuditOf(std::span<const std::uint8_t> data, const Document& doc) {
    EedAuditResult t;

    const auto reader = EntityReader::ForVersion(doc.Version());

    std::vector<const Document::FrameInfo*> frames;
    frames.reserve(doc.Frames().size());
    for (const auto& f : doc.Frames())
        if (f.eed_start_bit >= 0) frames.push_back(&f);
    std::stable_sort(frames.begin(), frames.end(),
                     [](const Document::FrameInfo* a, const Document::FrameInfo* b) {
                         return a->handle < b->handle;
                     });

    for (const auto* rec : frames) {

        const std::int64_t frame_end_bit =
            (static_cast<std::int64_t>(rec->body_start) + static_cast<std::int64_t>(rec->size_bytes)) * 8;
        const EedWalk walk = WalkEedChain(data, rec->eed_start_bit, frame_end_bit);
        if (!walk.ok) {
            t.abandon++;
            t.abandon_lines.push_back(
                "eed-abandon h=" + HexHandle(rec->handle) +
                " t=" + std::to_string(rec->type_code) +
                " lt=" + HexCode(reader->CanonicalType(rec->type_code)) +
                " v=" + std::string(doc.Signature()) +
                " kind=" + std::string(FrameOutcomeName(rec->outcome)) +
                " eedStart=" + std::to_string(rec->eed_start_bit) +
                " reason=" + walk.reason);
            continue;
        }

        t.unregistered++;
        t.chunks += static_cast<int>(walk.chunks.size());
        bool rec_has_col = false;
        for (const auto& chunk : walk.chunks) {
            const auto payload = ShiftedBytes(data, chunk.payload_bit,
                                              static_cast<std::size_t>(chunk.size));
            if (!HasColumnInfoMarker(payload)) continue;
            t.col_chunks++;
            rec_has_col = true;
            const int bb = PrefixAt(data, chunk.prefix_bit);
            if (bb == 1) t.bb01++;
            else if (bb == 0) t.bb00++;
            if (chunk.size >= 128 && chunk.size <= 255) t.bb_signed_trap++;
        }
        if (rec_has_col && reader->CanonicalType(rec->type_code) == kWireMText) {
            t.col_mtext++;
            t.col_handles.push_back(HexHandle(rec->handle));
        }
    }
    return t;
}

}
