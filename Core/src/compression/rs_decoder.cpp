#include "dwg/core/compression/rs_decoder.hpp"

#include <algorithm>
#include <cstring>
#include <limits>

namespace dwg::core::compression {
namespace {

constexpr std::int64_t kMaxExtendCount = std::numeric_limits<int>::max() / 2;

struct Cursor {
    std::span<const std::uint8_t> src;
    std::size_t ip = 0;
    std::size_t ip_end = 0;
    std::vector<std::uint8_t>* dst = nullptr;
    std::size_t op = 0;
    std::vector<std::size_t>* literal_offsets = nullptr;

    [[nodiscard]] bool SourceLeft() const noexcept { return ip < ip_end; }
    [[nodiscard]] bool DstLeft() const noexcept { return op < dst->size(); }
};

int ReadLiteralLength(int opcode, Cursor& c) {
    std::int64_t low_bits = opcode & 0x0F;
    if (low_bits == 0) {
        std::uint8_t last = 0;
        while (c.ip < c.ip_end && (last = c.src[c.ip++]) == 0) low_bits += 0xFF;
        low_bits += 0xF + last;
    }
    return static_cast<int>(std::min(low_bits, kMaxExtendCount)) + 3;
}

int ReadExtendedCount(int initial, int add_bits, Cursor& c) {
    std::int64_t count = initial & add_bits;
    if (count == 0) {
        std::uint8_t last = 0;
        while (c.ip < c.ip_end && (last = c.src[c.ip++]) == 0) count += 0xFF;
        count += last + add_bits;
    }
    return static_cast<int>(std::min(count, kMaxExtendCount));
}

int ReadTwoByteOffset(Cursor& c, int plus, int& distance) {
    const int first = c.src[c.ip++];
    const int second = c.src[c.ip++];
    distance |= first >> 2;
    distance |= second << 6;
    distance += plus;
    return first;
}

std::uint8_t CopyLiterals(int count, Cursor& c) {
    const std::size_t limit = c.dst->size();
    const std::size_t src_end = c.ip_end;
    if (count > 0) {
        std::size_t n = static_cast<std::size_t>(count);
        if (c.ip + n > src_end) n = src_end - c.ip;
        if (c.op + n > limit) n = limit - c.op;
        if (n > 0) {
            if (c.literal_offsets != nullptr) {
                for (std::size_t i = 0; i < n; ++i)
                    (*c.literal_offsets)[c.op + i] = c.ip + i;
            }
            std::memcpy(c.dst->data() + c.op, c.src.data() + c.ip, n);
            c.ip += n;
            c.op += n;
        } else if (c.ip >= src_end) {

            const std::size_t avail = src_end - c.ip;
            c.ip += std::min(static_cast<std::size_t>(count), avail);
        }
    }
    return c.ip < src_end ? c.src[c.ip++] : static_cast<std::uint8_t>(0x11);
}

bool DecodeCoreInner(Cursor& c) {
    const std::size_t limit = c.dst->size();
    if (c.ip >= c.ip_end || limit == 0) return true;

    int opcode = c.src[c.ip++];
    if ((opcode & 0xF0) == 0) opcode = CopyLiterals(ReadLiteralLength(opcode, c), c);

    while (c.ip < c.ip_end && c.op < limit && opcode != 0x11) {
        int match_bytes = 0;
        int match_distance = 0;
        if (opcode < 0x10 || opcode >= 0x40) {

            match_bytes = (opcode >> 4) - 1;
            if (c.ip >= c.ip_end) return false;
            const int b2 = c.src[c.ip++];
            match_distance = (((opcode >> 2) & 3) | (b2 << 2)) + 1;
        } else if (opcode < 0x20) {

            match_bytes = ReadExtendedCount(opcode & 7, 7, c) + 2;
            match_distance = (opcode & 8) << 11;
            if (c.ip + 2 > c.ip_end) return false;
            opcode = ReadTwoByteOffset(c, 0x4000, match_distance);
        } else {

            match_bytes = ReadExtendedCount(opcode & 0x1F, 0x1F, c) + 2;
            match_distance = 0;
            if (c.ip + 2 > c.ip_end) return false;
            opcode = ReadTwoByteOffset(c, 1, match_distance);
        }

        if (match_bytes < 0 || match_distance < 0 ||
            static_cast<std::size_t>(match_distance) > c.op ||
            c.op + static_cast<std::size_t>(match_bytes) > limit) {
            return false;
        }

        const std::size_t src_pos = c.op - static_cast<std::size_t>(match_distance);
        for (int i = 0; i < match_bytes; ++i)
            (*c.dst)[c.op + static_cast<std::size_t>(i)] = (*c.dst)[src_pos + static_cast<std::size_t>(i)];
        c.op += static_cast<std::size_t>(match_bytes);

        int lit_len = opcode & 3;
        if (lit_len == 0) {
            if (c.ip >= c.ip_end) break;
            opcode = c.src[c.ip++];
            if ((opcode & 0xF0) == 0) lit_len = ReadLiteralLength(opcode, c);
        }

        if (lit_len > 0) {
            if (c.op + static_cast<std::size_t>(lit_len) > limit) break;
            opcode = CopyLiterals(lit_len, c);
        }
    }

    return true;
}

}

std::optional<std::vector<std::uint8_t>> TryDecompress(std::span<const std::uint8_t> source,
                                                       std::size_t decompressed_size) {
    if (decompressed_size > static_cast<std::size_t>(kMaxReasonableSize)) return std::nullopt;
    std::vector<std::uint8_t> dst(decompressed_size, 0);
    Cursor c{source, 0, source.size(), &dst, 0};
    if (!DecodeCoreInner(c)) return std::nullopt;
    if (c.op != dst.size()) return std::nullopt;
    return dst;
}

std::optional<DecodeResult> TryDecompressSection(std::span<const std::uint8_t> source,
                                                 std::size_t max_output_size) {
    if (max_output_size > static_cast<std::size_t>(kMaxReasonableSize)) return std::nullopt;
    DecodeResult result;
    result.output.assign(max_output_size, 0);
    Cursor c{source, 0, source.size(), &result.output, 0};
    const bool ok = DecodeCoreInner(c);
    if (!ok && c.op == 0) return std::nullopt;
    result.completed = ok;

    result.output.resize(c.op);
    return result;
}

std::optional<LiteralMapResult> TryDecompressSectionWithLiteralMap(
    std::span<const std::uint8_t> source, std::size_t max_output_size) {
    if (max_output_size > static_cast<std::size_t>(kMaxReasonableSize)) return std::nullopt;
    LiteralMapResult result;
    result.decoded.output.assign(max_output_size, 0);
    result.literal_offsets.assign(max_output_size, std::numeric_limits<std::size_t>::max());
    Cursor c{source, 0, source.size(), &result.decoded.output, 0,
             &result.literal_offsets};
    const bool ok = DecodeCoreInner(c);
    if (!ok && c.op == 0) return std::nullopt;
    result.decoded.completed = ok;
    result.decoded.output.resize(c.op);
    result.literal_offsets.resize(c.op);
    return result;
}

std::vector<std::uint8_t> DecodeLenient(std::span<const std::uint8_t> source,
                                        std::size_t max_output_size) noexcept {
    const std::size_t budget = std::min(max_output_size, static_cast<std::size_t>(kMaxReasonableSize));
    std::vector<std::uint8_t> dst(budget, 0);
    Cursor c{source, 0, source.size(), &dst, 0};

    DecodeCoreInner(c);
    dst.resize(c.op);
    return dst;
}

}
