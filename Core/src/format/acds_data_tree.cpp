#include "dwg/core/format/acds_data_tree.hpp"

#include <algorithm>
#include <cstring>

namespace dwg::core::format {
namespace {

constexpr int kSegmentHeaderSize = 48;
constexpr std::uint16_t kSegmentSignature = 0xD5AC;
constexpr std::size_t kAcdsHeaderBytes = 56;

const std::string kAcisStart = "ACIS ";
const std::string kAcisEnd = "End-of-ACIS";
const std::string kAsmStart = "ASM BinaryFile";
constexpr std::uint8_t kAcisPad = 0x70;

const std::vector<std::uint8_t> kAsmEnd = {
    0x11, 0x0E, 0x03, static_cast<std::uint8_t>('E'), static_cast<std::uint8_t>('n'),
    static_cast<std::uint8_t>('d'), 0x0E, 0x02, static_cast<std::uint8_t>('o'),
    static_cast<std::uint8_t>('f'), 0x0E, 0x03, static_cast<std::uint8_t>('A'),
    static_cast<std::uint8_t>('S'), static_cast<std::uint8_t>('M'), 0x0D, 0x04,
    static_cast<std::uint8_t>('d'), static_cast<std::uint8_t>('a'), static_cast<std::uint8_t>('t'),
    static_cast<std::uint8_t>('a'),
};

constexpr std::uint32_t kDirectoryRecordTag = 0x14;
constexpr std::uint32_t kDirectoryRecordKind = 0x01;

bool InRange(const std::span<const std::uint8_t>& d, const std::size_t off,
             const std::size_t n) noexcept {
    return off <= d.size() && n <= d.size() - off;
}

std::uint16_t ReadU16(const std::span<const std::uint8_t>& d, const std::size_t off) noexcept {
    if (!InRange(d, off, 2)) return 0;
    return static_cast<std::uint16_t>(d[off] | (d[off + 1] << 8));
}

std::uint32_t ReadU32(const std::span<const std::uint8_t>& d, const std::size_t off) noexcept {
    if (!InRange(d, off, 4)) return 0;
    return static_cast<std::uint32_t>(d[off]) | (static_cast<std::uint32_t>(d[off + 1]) << 8) |
           (static_cast<std::uint32_t>(d[off + 2]) << 16) |
           (static_cast<std::uint32_t>(d[off + 3]) << 24);
}

std::uint64_t ReadU64(const std::span<const std::uint8_t>& d, const std::size_t off) noexcept {
    if (!InRange(d, off, 8)) return 0;
    std::uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v |= static_cast<std::uint64_t>(d[off + i]) << (8 * i);
    return v;
}

bool StartsAt(const std::span<const std::uint8_t>& d, const std::int64_t at,
              const std::string& needle) noexcept {
    if (at < 0 || static_cast<std::size_t>(at) + needle.size() > d.size()) return false;
    for (std::size_t i = 0; i < needle.size(); ++i) {
        if (d[static_cast<std::size_t>(at) + i] != static_cast<std::uint8_t>(needle[i]))
            return false;
    }
    return true;
}

bool EndsAt(const std::span<const std::uint8_t>& d, const std::int64_t end,
            const std::vector<std::uint8_t>& needle) noexcept {
    return StartsAt(d, end - static_cast<std::int64_t>(needle.size()), std::string(
        needle.begin(), needle.end()));
}

std::int64_t IndexOf(const std::span<const std::uint8_t>& d, const std::string& needle,
                     const std::int64_t from, const std::int64_t to) noexcept {
    if (needle.empty() || to - from < static_cast<std::int64_t>(needle.size())) return -1;
    for (std::int64_t i = from; i + static_cast<std::int64_t>(needle.size()) <= to; ++i) {
        std::size_t j = 0;
        while (j < needle.size() && d[static_cast<std::size_t>(i + j)] ==
                                        static_cast<std::uint8_t>(needle[j])) ++j;
        if (j == needle.size()) return i;
    }
    return -1;
}

bool IsPayloadStart(const std::span<const std::uint8_t>& d, const std::int64_t at) noexcept {
    return StartsAt(d, at, kAcisStart) || StartsAt(d, at, kAsmStart);
}

std::int64_t FirstPayloadStart(const std::span<const std::uint8_t>& d,
                               const std::int64_t from) noexcept {
    for (std::int64_t i = std::max<std::int64_t>(from, 0); i < static_cast<std::int64_t>(d.size());
         ++i) {
        if (IsPayloadStart(d, i)) return i;
    }
    return -1;
}

bool IsSatHeaderAt(const std::span<const std::uint8_t>& d, const std::int64_t at) noexcept {
    std::int64_t i = at;
    for (int f = 0; f < 4; ++f) {
        const std::int64_t start = i;
        while (i < static_cast<std::int64_t>(d.size()) && d[static_cast<std::size_t>(i)] >= '0' &&
               d[static_cast<std::size_t>(i)] <= '9')
            ++i;
        const std::int64_t digits = i - start;
        if (digits < 1 || digits > 6) return false;
        if (f < 3) {
            if (i >= static_cast<std::int64_t>(d.size()) ||
                d[static_cast<std::size_t>(i)] != static_cast<std::uint8_t>(' '))
                return false;
            ++i;
        }
    }
    return true;
}

AcDsDataTree::SegmentKind KindOfName(const std::string& name) noexcept {
    if (name == "segidx") return AcDsDataTree::SegmentKind::kSegidx;
    if (name == "datidx") return AcDsDataTree::SegmentKind::kDatidx;
    if (name == "_data_") return AcDsDataTree::SegmentKind::kData;
    if (name == "schidx") return AcDsDataTree::SegmentKind::kSchidx;
    if (name == "schdat") return AcDsDataTree::SegmentKind::kSchdat;
    if (name == "search") return AcDsDataTree::SegmentKind::kSearch;
    if (name == "blob01") return AcDsDataTree::SegmentKind::kBlob01;
    if (name == "prvsav") return AcDsDataTree::SegmentKind::kPrvsav;
    if (name == "freesp") return AcDsDataTree::SegmentKind::kFreesp;
    return AcDsDataTree::SegmentKind::kUnknown;
}

}

bool AcDsDataTree::TryParse(const std::span<const std::uint8_t> bytes, AcDsDataTree& out) {
    out = AcDsDataTree{};
    const auto& d = bytes;
    if (d.size() < kAcdsHeaderBytes) return false;

    AcDsDataTree t;
    t.data_.assign(d.begin(), d.end());

    t.file_header_size_ = ReadU16(d, 4);
    t.header_version_ = ReadU16(d, 6);
    t.ds_version_ = ReadU32(d, 5 * 4);
    t.segidx_offset_ = ReadU32(d, 6 * 4);
    t.num_segidx_ = ReadU32(d, 8 * 4);
    t.schidx_segidx_ = ReadU32(d, 9 * 4);
    t.datidx_segidx_ = ReadU32(d, 10 * 4);
    t.search_segidx_ = ReadU32(d, 11 * 4);
    t.prvsav_segidx_ = ReadU32(d, 12 * 4);
    t.file_size_ = ReadU32(d, 13 * 4);

    if (t.segidx_offset_ + kSegmentHeaderSize > d.size()) return false;
    if (t.num_segidx_ == 0 || t.num_segidx_ > 4096) return false;
    if (t.file_header_size_ > t.segidx_offset_) return false;

    const std::size_t idx_base = t.segidx_offset_ + kSegmentHeaderSize;
    if (idx_base + static_cast<std::size_t>(t.num_segidx_) * 12 > d.size()) return false;

    for (std::uint32_t i = 0; i < t.num_segidx_; ++i) {
        const std::size_t slot = idx_base + static_cast<std::size_t>(i) * 12;
        const std::uint32_t off = static_cast<std::uint32_t>(ReadU64(d, slot));
        if (off == 0) continue;
        if (off + kSegmentHeaderSize > d.size()) continue;
        if (ReadU16(d, off) != kSegmentSignature) continue;
        Segment seg;
        seg.offset = off;
        seg.name.assign(reinterpret_cast<const char*>(d.data() + off + 2), 6);
        while (!seg.name.empty() && seg.name.back() == '\0') seg.name.pop_back();
        seg.kind = KindOfName(seg.name);
        seg.seg_size = ReadU32(d, off + 8 + 2 * 4);
        seg.data_algn_offset = ReadU32(d, off + 8 + 6 * 4);
        seg.obj_data_algn_offset = ReadU32(d, off + 8 + 7 * 4);
        t.segments_.push_back(std::move(seg));
    }

    out = std::move(t);
    return true;
}

bool AcDsDataTree::TryGetAcisBlob(const std::uint64_t obj_handle,
                                  std::vector<std::uint8_t>& blob) const {
    blob.clear();
    if (obj_handle == 0) return false;
    const std::span<const std::uint8_t> d(data_);

    for (std::size_t pos = 0; pos + 8 <= d.size(); ++pos) {
        if (ReadU64(d, pos) != obj_handle) continue;
        const std::size_t win_from = pos + 8;
        const std::size_t win_to = std::min(win_from + 128, d.size());
        if (TryAdjacentSab(win_from, win_to, blob)) return true;
        if (TryAdjacentSat(win_from, win_to, blob)) return true;
    }
    return TryGetByOffsetRoute(obj_handle, blob);
}

std::size_t AcDsDataTree::CountAcisPayloads() const noexcept {
    const std::span<const std::uint8_t> d(data_);
    static const std::string kSab = "ACIS BinaryFile";
    static const std::string kAsm = "ASM BinaryFile";
    std::size_t n = 0;
    for (std::int64_t i = 0; i + static_cast<std::int64_t>(kSab.size()) <=
                                    static_cast<std::int64_t>(d.size());
         ++i) {
        if (StartsAt(d, i, kSab) || StartsAt(d, i, kAsm)) ++n;
    }
    return n;
}

bool AcDsDataTree::TryAdjacentSab(const std::size_t win_from, const std::size_t win_to,
                                  std::vector<std::uint8_t>& blob) const {
    const std::span<const std::uint8_t> d(data_);

    const std::int64_t s_acis = IndexOf(d, kAcisStart, static_cast<std::int64_t>(win_from),
                                        static_cast<std::int64_t>(win_to));
    const std::int64_t s_asm = IndexOf(d, kAsmStart, static_cast<std::int64_t>(win_from),
                                       static_cast<std::int64_t>(win_to));
    const std::int64_t s = (s_acis < 0) ? s_asm : ((s_asm < 0) ? s_acis : std::min(s_acis, s_asm));
    if (s < 0) return false;
    if (s - 4 < static_cast<std::int64_t>(win_from)) return false;
    const std::uint32_t len = ReadU32(d, static_cast<std::size_t>(s - 4));
    if (len < kAcisEnd.size() + 8 ||
        s + static_cast<std::int64_t>(len) > static_cast<std::int64_t>(d.size()))
        return false;

    const std::int64_t end = s + static_cast<std::int64_t>(len);

    const bool closed = end < static_cast<std::int64_t>(d.size()) &&
                        d[static_cast<std::size_t>(end)] == kAcisPad;
    if (IndexOf(d, kAcisEnd, s, end) < 0 && !closed) return false;

    blob.assign(d.begin() + s, d.begin() + end);
    return true;
}

bool AcDsDataTree::TryAdjacentSat(const std::size_t win_from, const std::size_t win_to,
                                  std::vector<std::uint8_t>& blob) const {
    const std::span<const std::uint8_t> d(data_);
    for (std::int64_t s = static_cast<std::int64_t>(win_from) + 4;
         s + 8 <= static_cast<std::int64_t>(win_to); ++s) {
        if (!IsSatHeaderAt(d, s)) continue;
        bool b12 = s - 16 >= 0;
        for (std::int64_t k = s - 16; b12 && k < s - 4; ++k) {
            if (d[static_cast<std::size_t>(k)] != static_cast<std::uint8_t>('b')) b12 = false;
        }
        if (!b12) continue;
        const std::uint32_t len = ReadU32(d, static_cast<std::size_t>(s - 4));
        if (len < 16 || s + static_cast<std::int64_t>(len) > static_cast<std::int64_t>(d.size()))
            continue;

        const std::int64_t end = s + static_cast<std::int64_t>(len);
        const bool pad = end < static_cast<std::int64_t>(d.size()) &&
                         d[static_cast<std::size_t>(end)] == kAcisPad;
        std::int64_t e = end - 1;
        while (e >= s) {
            const std::uint8_t c = d[static_cast<std::size_t>(e)];
            if (c != ' ' && c != 0 && c != '\r' && c != '\n' && c != '\t') break;
            --e;
        }
        const bool hash = e >= s && d[static_cast<std::size_t>(e)] == static_cast<std::uint8_t>('#');
        if (!pad && !hash) continue;

        blob.assign(d.begin() + s, d.begin() + end);
        return true;
    }
    return false;
}

bool AcDsDataTree::TryGetByOffsetRoute(const std::uint64_t obj_handle,
                                       std::vector<std::uint8_t>& blob) const {
    const std::span<const std::uint8_t> d(data_);
    struct Record {
        std::int64_t pos = 0;
        std::uint64_t handle = 0;
        std::uint32_t off = 0;
    };
    std::vector<Record> records;

    for (std::int64_t pos = 12; pos + 12 <= static_cast<std::int64_t>(d.size()); ++pos) {
        if (ReadU32(d, static_cast<std::size_t>(pos - 4)) != kDirectoryRecordKind) continue;
        if (ReadU32(d, static_cast<std::size_t>(pos - 8)) != kDirectoryRecordTag) continue;
        const std::uint64_t h = ReadU64(d, static_cast<std::size_t>(pos));
        if (h == 0) continue;
        records.push_back({pos, h, ReadU32(d, static_cast<std::size_t>(pos + 8))});
    }
    if (records.empty()) return false;

    std::sort(records.begin(), records.end(),
              [](const Record& a, const Record& b) { return a.pos < b.pos; });
    std::size_t best_begin = 0;
    std::size_t best_len = 0;
    for (std::size_t i = 0; i < records.size();) {
        std::size_t j = i + 1;
        while (j < records.size() && records[j].pos - records[j - 1].pos == 20) ++j;
        if (j - i > best_len) {
            best_len = j - i;
            best_begin = i;
        }
        i = j;
    }
    records = std::vector<Record>(records.begin() + static_cast<std::ptrdiff_t>(best_begin),
                                  records.begin() + static_cast<std::ptrdiff_t>(best_begin +
                                                                                 best_len));
    const std::int64_t last_pos = records.back().pos;
    if (last_pos < 0) return false;

    const auto payload_at = [&](const std::int64_t s, std::vector<std::uint8_t>* out_blob) {
        if (s < 4 || s >= static_cast<std::int64_t>(d.size())) return false;
        if (!IsPayloadStart(d, s)) return false;
        const std::uint32_t len = ReadU32(d, static_cast<std::size_t>(s - 4));
        if (len < kAcisEnd.size() + 8 ||
            s + static_cast<std::int64_t>(len) > static_cast<std::int64_t>(d.size()))
            return false;
        const std::int64_t end = s + static_cast<std::int64_t>(len);
        const bool closed =
            (end < static_cast<std::int64_t>(d.size()) &&
             d[static_cast<std::size_t>(end)] == kAcisPad) ||
            IndexOf(d, kAcisEnd, s, end) >= 0 || EndsAt(d, end, kAsmEnd);
        if (!closed) return false;
        out_blob->assign(d.begin() + s, d.begin() + end);
        return true;
    };

    std::vector<std::int64_t> origins;
    if (const std::int64_t o1 = FirstPayloadStart(d, last_pos + 12); o1 >= 0) origins.push_back(o1);
    for (std::int64_t j = last_pos + 12; j + 4 <= static_cast<std::int64_t>(d.size()); ++j) {
        const std::uint32_t len = ReadU32(d, static_cast<std::size_t>(j));
        if (len < 16 || len > static_cast<std::uint32_t>(d.size())) continue;
        if (j + 4 + static_cast<std::int64_t>(len) > static_cast<std::int64_t>(d.size())) continue;
        origins.push_back(j + 4);
        break;
    }
    if (origins.empty()) return false;

    std::int64_t best_origin = -1;
    std::size_t best_hits = 0;
    for (const auto o : origins) {
        std::size_t hits = 0;
        for (const auto& r : records) {
            std::vector<std::uint8_t> scratch;
            if (payload_at(o + static_cast<std::int64_t>(r.off), &scratch)) ++hits;
        }
        if (hits > best_hits) {
            best_hits = hits;
            best_origin = o;
        }
    }
    if (best_origin < 0) return false;

    for (const auto& r : records) {
        if (r.handle != obj_handle) continue;
        return payload_at(best_origin + static_cast<std::int64_t>(r.off), &blob);
    }
    return false;
}

}
