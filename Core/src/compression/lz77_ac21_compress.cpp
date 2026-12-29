#include "dwg/core/compression/lz77_ac21_compress.hpp"

#include <array>
#include <cstring>

namespace dwg::core::compression {
namespace {

constexpr int kHashSize = 1 << 15;
constexpr int kHashMask = kHashSize - 1;
constexpr int kMinMatch = 3;
constexpr int kMaxChain = 64;
constexpr int kMaxOffset = 65536;
constexpr int kWindowMask = kMaxOffset - 1;

std::array<std::uint8_t, 32> BuildInversePermutation(int n) {
    std::array<std::uint8_t, 32> f{};
    auto a1 = [&](int si, int di) { f[di] = static_cast<std::uint8_t>(si); };
    auto a2 = [&](int si, int di) {
        f[di] = static_cast<std::uint8_t>(si + 1);
        f[di + 1] = static_cast<std::uint8_t>(si);
    };
    auto a3 = [&](int si, int di) {
        f[di] = static_cast<std::uint8_t>(si + 2);
        f[di + 1] = static_cast<std::uint8_t>(si + 1);
        f[di + 2] = static_cast<std::uint8_t>(si);
    };
    auto a4 = [&](int si, int di) {
        for (int i = 0; i < 4; ++i) f[di + i] = static_cast<std::uint8_t>(si + i);
    };
    auto a8 = [&](int si, int di) { a4(si, di); a4(si + 4, di + 4); };
    auto a16 = [&](int si, int di) { a8(si + 8, di); a8(si, di + 8); };

    switch (n) {
        case 0: break;
        case 1: a1(0, 0); break;
        case 2: a2(0, 0); break;
        case 3: a3(0, 0); break;
        case 4: a4(0, 0); break;
        case 5: a1(4, 0); a4(0, 1); break;
        case 6: a1(5, 0); a4(1, 1); a1(0, 5); break;
        case 7: a2(5, 0); a4(1, 2); a1(0, 6); break;
        case 8: a8(0, 0); break;
        case 9: a1(8, 0); a8(0, 1); break;
        case 10: a1(9, 0); a8(1, 1); a1(0, 9); break;
        case 11: a2(9, 0); a8(1, 2); a1(0, 10); break;
        case 12: a4(8, 0); a8(0, 4); break;
        case 13: a1(12, 0); a4(8, 1); a8(0, 5); break;
        case 14: a1(13, 0); a4(9, 1); a8(1, 5); a1(0, 13); break;
        case 15: a2(13, 0); a4(9, 2); a8(1, 6); a1(0, 14); break;
        case 16: a16(0, 0); break;
        case 17: a8(9, 0); a1(8, 8); a8(0, 9); break;
        case 18: a1(17, 0); a16(1, 1); a1(0, 17); break;
        case 19: a3(16, 0); a16(0, 3); break;
        case 20: a4(16, 0); a8(8, 4); a8(0, 12); break;
        case 21: a1(20, 0); a4(16, 1); a8(8, 5); a8(0, 13); break;
        case 22: a2(20, 0); a4(16, 2); a8(8, 6); a8(0, 14); break;
        case 23: a3(20, 0); a4(16, 3); a8(8, 7); a8(0, 15); break;
        case 24: a8(16, 0); a16(0, 8); break;
        case 25: a8(17, 0); a1(16, 8); a16(0, 9); break;
        case 26: a1(25, 0); a8(17, 1); a1(16, 9); a16(0, 10); break;
        case 27: a2(25, 0); a8(17, 2); a1(16, 10); a16(0, 11); break;
        case 28: a4(24, 0); a8(16, 4); a8(8, 12); a8(0, 20); break;
        case 29: a1(28, 0); a4(24, 1); a8(16, 5); a8(8, 13); a8(0, 21); break;
        case 30: a2(28, 0); a4(24, 2); a8(16, 6); a8(8, 14); a8(0, 22); break;
        case 31: a1(30, 0); a4(26, 1); a8(18, 5); a8(10, 13); a8(2, 21); a2(0, 29); break;
        default: break;
    }
    return f;
}

struct ReorderTables {
    std::array<std::array<std::uint8_t, 32>, 32> t{};
    ReorderTables() {
        for (int n = 0; n < 32; ++n) t[n] = BuildInversePermutation(n);
    }
};

const ReorderTables kReorder{};

struct MatchEncoding {
    std::uint8_t b[5]{};
    int len = 0;
    std::uint8_t operator[](int i) const { return b[i]; }
};

MatchEncoding EncodeCompact(int length, int offset, int trail) {
    const int o = offset - 1;
    MatchEncoding e;
    e.b[0] = static_cast<std::uint8_t>((length << 4) | (o & 0x0F));
    e.b[1] = static_cast<std::uint8_t>(((o >> 4) << 3) | (trail & 7));
    e.len = 2;
    return e;
}

MatchEncoding EncodeShort(int length, int offset, int trail) {
    const int o = offset - 1;
    MatchEncoding e;
    e.b[0] = static_cast<std::uint8_t>(0x10 | ((length - 3) & 0x0F));
    e.b[1] = static_cast<std::uint8_t>(o & 0xFF);
    e.b[2] = static_cast<std::uint8_t>((((o >> 8) & 0x1F) << 3) | (trail & 7));
    e.len = 3;
    return e;
}

MatchEncoding EncodeLong(int length, int offset, int trail) {
    const int o = offset - 1;
    const int len_base = length - 19;
    const int extra = len_base >= 16 ? 0x80 : 0;
    MatchEncoding e;
    e.b[0] = static_cast<std::uint8_t>(len_base & 0x0F);
    e.b[1] = static_cast<std::uint8_t>(o & 0xFF);
    e.b[2] = static_cast<std::uint8_t>(extra | (((o >> 8) & 0x0F) << 3) | (trail & 7));
    e.len = 3;
    return e;
}

MatchEncoding EncodeExtended(int length, int offset, int trail) {
    MatchEncoding e;
    e.b[0] = static_cast<std::uint8_t>(0x20 | (length & 7));
    e.b[1] = static_cast<std::uint8_t>(offset & 0xFF);
    e.b[2] = static_cast<std::uint8_t>((offset >> 8) & 0xFF);
    e.b[3] = static_cast<std::uint8_t>((length & 0xF8) | (trail & 7));
    e.len = 4;
    return e;
}

MatchEncoding EncodeExtendedLong(int length, int offset, int trail) {
    const int o = offset - 1;
    const int adj = length - 0x100;
    MatchEncoding e;
    e.b[0] = static_cast<std::uint8_t>(0x28 | (adj & 7));
    e.b[1] = static_cast<std::uint8_t>(o & 0xFF);
    e.b[2] = static_cast<std::uint8_t>((o >> 8) & 0xFF);
    e.b[3] = static_cast<std::uint8_t>((adj >> 3) & 0xFF);
    e.b[4] = static_cast<std::uint8_t>((((adj >> 11) & 0x1F) << 3) | (trail & 7));
    e.len = 5;
    return e;
}

MatchEncoding EncodeMatch(int length, int offset, int trail) {
    if (length >= 3 && length <= 14 && offset >= 1 && offset <= 512)
        return EncodeCompact(length, offset, trail);
    if (length >= 19 && length <= 50 && offset >= 1 && offset <= 4096)
        return EncodeLong(length, offset, trail);
    if (length >= 3 && length <= 18 && offset >= 1 && offset <= 8192)
        return EncodeShort(length, offset, trail);
    if (length <= 255 && offset <= 0xFFFF)
        return EncodeExtended(length, offset, trail);
    if (length >= 256 && offset >= 1 && offset <= 65536)
        return EncodeExtendedLong(length, offset, trail);
    return EncodeExtendedLong(std::min(length, 65791),
                              std::max(1, std::min(offset, 65536)), trail);
}

void EncodeLiteralLength(std::vector<std::uint8_t>& dest, int length) {
    const int basis = length - 8;
    if (basis < 0x0F) {
        dest.push_back(static_cast<std::uint8_t>(basis));
        return;
    }
    dest.push_back(0x0F);
    int remaining = basis - 0x0F;
    if (remaining < 0xFF) {
        dest.push_back(static_cast<std::uint8_t>(remaining));
        return;
    }
    dest.push_back(0xFF);
    remaining -= 0xFF;
    while (true) {
        if (remaining < 0xFFFF) {
            dest.push_back(static_cast<std::uint8_t>(remaining & 0xFF));
            dest.push_back(static_cast<std::uint8_t>((remaining >> 8) & 0xFF));
            break;
        }
        dest.push_back(0xFF);
        dest.push_back(0xFF);
        remaining -= 0xFFFF;
    }
}

class Compressor {
public:
    explicit Compressor(std::span<const std::uint8_t> source) : src_(source) {
        head_.fill(-1);
        prev_.fill(-1);
    }

    std::vector<std::uint8_t> Run();

private:
    void InsertHash(int pos) {
        if (pos + 2 >= static_cast<int>(src_.size())) return;
        const int h = Hash3(pos);
        prev_[pos & kWindowMask] = head_[h];
        head_[h] = pos;
    }

    int Hash3(int pos) const {
        return (src_[pos] * 961 + src_[pos + 1] * 31 + src_[pos + 2]) & kHashMask;
    }

    std::pair<int, int> FindMatch(int pos) {
        if (pos + 2 >= static_cast<int>(src_.size())) return {0, 0};

        const int h = Hash3(pos);
        int chain_pos = head_[h];
        int best_len = 0, best_off = 0, chain_count = 0;
        const int max_len = static_cast<int>(src_.size()) - pos;
        const int max_match = std::min(max_len, 65791);

        while (chain_pos >= 0 && chain_count < kMaxChain) {
            const int candidate = chain_pos;
            const int offset = pos - candidate;

            if (offset >= kMaxOffset || offset == 0) {
                chain_pos = prev_[candidate & kWindowMask];
                ++chain_count;
                continue;
            }

            if (best_len >= kMinMatch && pos + best_len < static_cast<int>(src_.size()) &&
                src_[candidate + best_len] != src_[pos + best_len]) {
                chain_pos = prev_[candidate & kWindowMask];
                ++chain_count;
                continue;
            }

            int len = 0;
            while (len < max_match && src_[candidate + len] == src_[pos + len]) ++len;

            if (len > best_len) {
                best_len = len;
                best_off = offset;
                if (len == max_match) break;
            }

            chain_pos = prev_[candidate & kWindowMask];
            ++chain_count;
        }

        if (best_len < kMinMatch) return {0, 0};
        return {best_len, best_off};
    }

    void EmitLiterals(int start, int count) {
        const int base_idx = static_cast<int>(out_.size());
        out_.resize(out_.size() + count, 0);

        int offset = 0;
        while (offset + 32 <= count) {
            const int di = base_idx + offset, si = start + offset;
            for (int i = 0; i < 4; ++i) {
                out_[di + i] = src_[si + 24 + i];
                out_[di + 4 + i] = src_[si + 28 + i];
                out_[di + 8 + i] = src_[si + 16 + i];
                out_[di + 12 + i] = src_[si + 20 + i];
                out_[di + 16 + i] = src_[si + 8 + i];
                out_[di + 20 + i] = src_[si + 12 + i];
                out_[di + 24 + i] = src_[si + i];
                out_[di + 28 + i] = src_[si + 4 + i];
            }
            offset += 32;
        }

        const int remaining = count - offset;
        if (remaining > 0) {
            const auto& table = kReorder.t[remaining];
            for (int d = 0; d < remaining; ++d)
                out_[base_idx + offset + table[d]] = src_[start + offset + d];
        }
    }

    void EmitTrailingLiterals(int start, int count) {
        const auto& table = kReorder.t[count];
        const int base_idx = static_cast<int>(out_.size());
        out_.resize(out_.size() + count, 0);
        for (int d = 0; d < count; ++d)
            out_[base_idx + table[d]] = src_[start + d];
    }

    void EmitPaddedLiteral(int start, int count) {
        const int padded_len = std::max(count, 8);
        EncodeLiteralLength(out_, padded_len);
        const int base_idx = static_cast<int>(out_.size());
        out_.resize(out_.size() + padded_len, 0);
        const auto& table = kReorder.t[padded_len];
        for (int d = 0; d < count; ++d)
            out_[base_idx + table[d]] = src_[start + d];
    }

    void EmitMatch(int length, int offset) {
        const auto enc = EncodeMatch(length, offset, 0);
        for (int i = 0; i < enc.len; ++i) out_.push_back(enc[i]);
    }

    void EmitChainedMatch(int length, int offset) {
        auto enc = EncodeMatch(length, offset, 0);
        if ((enc.b[0] >> 4) == 0) enc = EncodeExtended(length, offset, 0);
        for (int i = 0; i < enc.len; ++i) out_.push_back(enc[i]);
    }

    void PatchTrailingLiteral(int count) {
        out_.back() = static_cast<std::uint8_t>((out_.back() & 0xF8) | (count & 7));
    }

    int FindFirstMatchAfterMinLiteral(int start) {
        const int src_len = static_cast<int>(src_.size());
        if (src_len <= 8) return src_len;

        for (int i = start; i < start + std::min(8, src_len); ++i) InsertHash(i);

        int pos = start + 8;
        while (pos + 2 < src_len) {
            InsertHash(pos);
            const auto [ml, mo] = FindMatch(pos);
            (void)mo;
            if (ml >= kMinMatch) return pos;
            ++pos;
        }
        return src_len;
    }

    std::span<const std::uint8_t> src_;
    std::vector<std::uint8_t> out_;
    std::array<int, kHashSize> head_{};
    std::array<int, kMaxOffset> prev_{};
};

std::vector<std::uint8_t> Compressor::Run() {
    const int src_len = static_cast<int>(src_.size());

    if (src_len < 8) {
        EncodeLiteralLength(out_, 8);
        for (int i = 0; i < 8; ++i)
            out_.push_back(i < src_len ? src_[i] : static_cast<std::uint8_t>(0));
        return std::move(out_);
    }

    int pos = 0;
    bool last_was_match = false;

    const int literal_end = FindFirstMatchAfterMinLiteral(0);
    const int literal_count = std::min(literal_end, src_len);
    EncodeLiteralLength(out_, literal_count);
    EmitLiterals(0, literal_count);
    pos = literal_count;

    while (pos < src_len) {
        const auto [match_len, match_off] = FindMatch(pos);

        if (match_len < kMinMatch || pos + match_len > src_len) {

            const int literal_start = pos;
            InsertHash(pos);
            ++pos;
            while (pos < src_len) {
                const auto [ml, mo] = FindMatch(pos);
                (void)mo;
                if (ml >= kMinMatch && pos - literal_start >= 8) break;
                InsertHash(pos);
                ++pos;
            }

            const int lit_len = pos - literal_start;
            if (lit_len >= 8) {
                EncodeLiteralLength(out_, lit_len);
                EmitLiterals(literal_start, lit_len);
                last_was_match = false;
            } else if (pos >= src_len && last_was_match && lit_len <= 7) {

                PatchTrailingLiteral(lit_len);
                EmitTrailingLiterals(literal_start, lit_len);
            } else {

                EmitPaddedLiteral(literal_start, lit_len);
                last_was_match = false;
            }
            continue;
        }

        EmitMatch(match_len, match_off);
        last_was_match = true;
        const int end = pos + match_len;
        for (int i = pos; i < end; ++i) InsertHash(i);
        pos = end;

        while (true) {
            if (pos >= src_len) break;

            const auto [next_len, next_off] = FindMatch(pos);
            if (next_len >= kMinMatch) {
                EmitChainedMatch(next_len, next_off);
                const int e = pos + next_len;
                for (int i = pos; i < e; ++i) InsertHash(i);
                pos = e;
                continue;
            }

            bool found_after_gap = false;
            for (int gap = 1; gap <= 7 && pos + gap < src_len; ++gap) {
                const auto [gl, go] = FindMatch(pos + gap);
                if (gl >= kMinMatch) {
                    PatchTrailingLiteral(gap);
                    EmitTrailingLiterals(pos, gap);
                    for (int i = pos; i < pos + gap; ++i) InsertHash(i);
                    pos += gap;

                    EmitMatch(gl, go);
                    const int e = pos + gl;
                    for (int i = pos; i < e; ++i) InsertHash(i);
                    pos = e;
                    found_after_gap = true;
                    break;
                }
            }

            if (!found_after_gap) {
                const int remaining = src_len - pos;
                if (remaining > 0 && remaining <= 7) {
                    PatchTrailingLiteral(remaining);
                    EmitTrailingLiterals(pos, remaining);
                    for (int i = pos; i < src_len; ++i) InsertHash(i);
                    pos = src_len;
                }
                break;
            }
        }
    }

    return std::move(out_);
}

}

std::vector<std::uint8_t> CompressAc21(std::span<const std::uint8_t> source) {
    if (source.empty()) return {0x00};
    Compressor c(source);
    return c.Run();
}

}
