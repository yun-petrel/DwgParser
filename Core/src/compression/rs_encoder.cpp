#include "dwg/core/compression/rs_encoder.hpp"

#include <algorithm>
#include <vector>

namespace dwg::core::compression {
namespace {

constexpr int kMinMatch = 3;
constexpr int kMaxMatchLength = 65535;
constexpr int kHashBits = 15;
constexpr int kHashSize = 1 << kHashBits;
constexpr int kHashMask = kHashSize - 1;
constexpr int kMaxChain = 128;

constexpr int kTailPadBytes = 2;

void AppendTerminator(std::vector<std::uint8_t>& out) {
    out.push_back(0x11);
    out.insert(out.end(), kTailPadBytes, 0x00);
}

class SectionCompressor {
public:
    explicit SectionCompressor(std::span<const std::uint8_t> src)
        : src_(src),
          n_(static_cast<int>(src.size())),
          head_(static_cast<std::size_t>(kHashSize), -1),
          prev_(src.size() == 0 ? 0 : src.size(), -1) {
        out_.reserve(src_.size() + 16);
    }

    std::vector<std::uint8_t> Run() {
        int pos = 0;
        int lit_start = 0;
        bool last_was_match = false;
        int trail_idx = -1;

        while (pos < n_) {
            const auto [len, dist] = FindMatch(pos);
            if (len < kMinMatch) {
                Insert(pos);
                ++pos;
                continue;
            }

            const int gap = pos - lit_start;
            if (!last_was_match) {

                if (gap < 4) {
                    Insert(pos);
                    ++pos;
                    continue;
                }
                EmitLiteralRun(gap);
                EmitLiteralBytes(lit_start, gap);
            } else if (gap == 0) {

            } else if (gap <= 3) {

                PatchTrail(trail_idx, gap);
                EmitLiteralBytes(lit_start, gap);
            } else {
                EmitLiteralRun(gap);
                EmitLiteralBytes(lit_start, gap);
            }

            trail_idx = EmitMatch(len, dist);
            for (int i = pos; i < pos + len; ++i) Insert(i);
            pos += len;
            lit_start = pos;
            last_was_match = true;
        }

        const int tail = n_ - lit_start;
        if (!last_was_match) {

            EmitLiteralRun(tail);
            EmitLiteralBytes(0, tail);
        } else if (tail == 0) {

        } else if (tail <= 3) {
            PatchTrail(trail_idx, tail);
            EmitLiteralBytes(lit_start, tail);
        } else {
            EmitLiteralRun(tail);
            EmitLiteralBytes(lit_start, tail);
        }

        out_.push_back(0x11);
        out_.insert(out_.end(), kTailPadBytes, 0x00);
        return out_;
    }

private:

    void EmitLiteralRun(int len) {
        if (len <= 18) {
            out_.push_back(static_cast<std::uint8_t>(len - 3));
            return;
        }
        out_.push_back(0x00);
        EmitExtendedCount(len - 18);
    }

    void EmitExtendedCount(int rem) {
        const int k = (rem - 1) / 0xFF;
        const int last = rem - 0xFF * k;
        for (int i = 0; i < k; ++i) out_.push_back(0x00);
        out_.push_back(static_cast<std::uint8_t>(last));
    }

    void EmitLiteralBytes(int start, int count) {
        for (int i = 0; i < count; ++i)
            out_.push_back(src_[static_cast<std::size_t>(start + i)]);
    }

    int EmitMatch(int len, int dist) {

        if (dist <= 1024 && len <= 14) {
            const int d = dist - 1;
            const int idx = static_cast<int>(out_.size());
            out_.push_back(static_cast<std::uint8_t>(((len + 1) << 4) | ((d & 3) << 2)));
            out_.push_back(static_cast<std::uint8_t>(d >> 2));
            return idx;
        }

        if (dist <= 16384) {
            const int d = dist - 1;
            if (len <= 33) {
                out_.push_back(static_cast<std::uint8_t>(0x20 | (len - 2)));
            } else {
                out_.push_back(0x20);
                EmitExtendedCount(len - 33);
            }
            const int idx = static_cast<int>(out_.size());
            out_.push_back(static_cast<std::uint8_t>((d & 0x3F) << 2));
            out_.push_back(static_cast<std::uint8_t>((d >> 6) & 0xFF));
            return idx;
        }

        const int basis = dist - 0x4000;
        const int bit3 = (basis >> 14) & 1;
        const int op_base = 0x10 | (bit3 << 3);
        if (len <= 9) {
            out_.push_back(static_cast<std::uint8_t>(op_base | (len - 2)));
        } else {
            out_.push_back(static_cast<std::uint8_t>(op_base));
            EmitExtendedCount(len - 9);
        }
        const int trail = static_cast<int>(out_.size());
        out_.push_back(static_cast<std::uint8_t>((basis & 0x3F) << 2));
        out_.push_back(static_cast<std::uint8_t>((basis >> 6) & 0xFF));
        return trail;
    }

    void PatchTrail(int idx, int count) {
        out_[static_cast<std::size_t>(idx)] = static_cast<std::uint8_t>(
            (out_[static_cast<std::size_t>(idx)] & 0xFC) | (count & 3));
    }

    void Insert(int pos) {
        if (pos + 2 >= n_) return;
        const int h = Hash3(pos);
        prev_[static_cast<std::size_t>(pos)] = head_[static_cast<std::size_t>(h)];
        head_[static_cast<std::size_t>(h)] = pos;
    }

    int Hash3(int pos) const {
        return (static_cast<int>(src_[static_cast<std::size_t>(pos)]) * 961 +
                static_cast<int>(src_[static_cast<std::size_t>(pos + 1)]) * 31 +
                static_cast<int>(src_[static_cast<std::size_t>(pos + 2)])) &
               kHashMask;
    }

    std::pair<int, int> FindMatch(int pos) const {
        if (pos + 2 >= n_) return {0, 0};

        int cand = head_[static_cast<std::size_t>(Hash3(pos))];
        int best_len = 0;
        int best_dist = 0;
        int chain = 0;
        const int max_len = std::min(n_ - pos, kMaxMatchLength);

        while (cand >= 0 && chain < kMaxChain) {
            const int dist = pos - cand;
            if (dist > kRsMaxEncodableDistance) break;

            int len = 0;
            while (len < max_len &&
                   src_[static_cast<std::size_t>(cand + len)] ==
                       src_[static_cast<std::size_t>(pos + len)]) {
                ++len;
            }

            if (len > best_len && len >= kMinMatch && IsEncodable(len, dist)) {
                best_len = len;
                best_dist = dist;
                if (len == max_len) break;
            }

            cand = prev_[static_cast<std::size_t>(cand)];
            ++chain;
        }

        return best_len >= kMinMatch ? std::make_pair(best_len, best_dist) : std::make_pair(0, 0);
    }

    static bool IsEncodable(int len, int dist) {
        if (len < kMinMatch || dist < 1 || dist > kRsMaxEncodableDistance) return false;
        if (dist <= 16384) return true;
        return dist < 32768 ? len >= 4 : len >= 3;
    }

    std::span<const std::uint8_t> src_;
    int n_ = 0;
    std::vector<std::uint8_t> out_;
    std::vector<int> head_;
    std::vector<int> prev_;
};

}

std::size_t StoredRsSize(std::size_t decompressed_size) noexcept {
    if (decompressed_size < 4) return 0;
    std::size_t header = 1;
    if (decompressed_size > 18) {
        std::size_t r = decompressed_size - 0x12;
        while (r > 0xFF) {
            ++header;
            r -= 0xFF;
        }
        ++header;
    }
    return header + decompressed_size + 1 + kTailPadBytes;
}

std::vector<std::uint8_t> StoreRs(std::span<const std::uint8_t> data) {
    if (data.size() < 4) return {};

    std::vector<std::uint8_t> out;
    out.reserve(StoredRsSize(data.size()));
    if (data.size() <= 18) {
        out.push_back(static_cast<std::uint8_t>(data.size() - 3));
    } else {
        out.push_back(0x00);
        std::size_t r = data.size() - 0x12;
        while (r > 0xFF) {
            out.push_back(0x00);
            r -= 0xFF;
        }
        out.push_back(static_cast<std::uint8_t>(r));
    }
    out.insert(out.end(), data.begin(), data.end());
    AppendTerminator(out);
    return out;
}

std::vector<std::uint8_t> CompressRsStream(std::span<const std::uint8_t> data) {
    if (data.size() < 4) return {};
    SectionCompressor c(data);
    return c.Run();
}

std::vector<std::uint8_t> CompressRs(std::span<const std::uint8_t> data) {
    if (data.size() < 4) return {};
    const auto store = StoreRs(data);
    const auto lz = CompressRsStream(data);
    return lz.size() < store.size() ? lz : store;
}

}
