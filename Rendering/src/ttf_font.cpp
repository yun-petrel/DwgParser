#include "dwg/rendering/ttf_font.hpp"

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace dwg::rendering {
namespace {

std::uint16_t U16(const std::vector<std::uint8_t>& b, std::size_t off) noexcept {
    return static_cast<std::uint16_t>((static_cast<std::uint16_t>(b[off]) << 8) | b[off + 1]);
}
std::int16_t S16(const std::vector<std::uint8_t>& b, std::size_t off) noexcept {
    return static_cast<std::int16_t>(U16(b, off));
}
std::uint32_t U32(const std::vector<std::uint8_t>& b, std::size_t off) noexcept {
    return (static_cast<std::uint32_t>(b[off]) << 24) |
           (static_cast<std::uint32_t>(b[off + 1]) << 16) |
           (static_cast<std::uint32_t>(b[off + 2]) << 8) |
           static_cast<std::uint32_t>(b[off + 3]);
}
bool InRange(const std::vector<std::uint8_t>& b, std::size_t off, std::size_t len) noexcept {
    return off <= b.size() && len <= b.size() - off;
}

void FlattenQuad(std::vector<std::pair<double, double>>& out, double x1, double y1, double x2,
                 double y2) {
    const double x0 = out.back().first;
    const double y0 = out.back().second;
    constexpr int kSeg = 8;
    for (int i = 1; i <= kSeg; ++i) {
        const double t = static_cast<double>(i) / kSeg;
        const double u = 1.0 - t;
        out.emplace_back(u * u * x0 + 2 * u * t * x1 + t * t * x2,
                         u * u * y0 + 2 * u * t * y1 + t * t * y2);
    }
}

}

std::shared_ptr<const TtfFont> TtfFont::LoadFromFile(const std::string& path, int face_index) {
    if (face_index < 0) return nullptr;
    std::ifstream in;
    try {

        const std::u8string u8(reinterpret_cast<const char8_t*>(path.data()), path.size());
        in.open(std::filesystem::path(u8), std::ios::binary);
        if (!in) in.open(std::filesystem::path(path), std::ios::binary);
    } catch (...) {
        in.open(std::filesystem::path(path), std::ios::binary);
    }
    if (!in) return nullptr;

    in.seekg(0, std::ios::end);
    const std::streamoff total = in.tellg();
    if (total <= 0) return nullptr;
    in.seekg(0, std::ios::beg);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(total));
    in.read(reinterpret_cast<char*>(bytes.data()), total);
    const std::streamsize got = in.gcount();
    if (got <= 0) return nullptr;
    if (got != total) bytes.resize(static_cast<std::size_t>(got));
    return LoadFromMemory(std::move(bytes), face_index);
}

std::shared_ptr<const TtfFont> TtfFont::LoadFromMemory(std::vector<std::uint8_t> bytes,
                                                       int face_index) {
    if (face_index < 0) return nullptr;
    auto font = std::shared_ptr<TtfFont>(new TtfFont());
    font->face_index_ = static_cast<std::uint32_t>(face_index);
    font->bytes_ = std::move(bytes);
    if (!font->Parse()) return nullptr;
    font->valid_ = true;
    return font;
}

bool TtfFont::Parse() {
    if (!InRange(bytes_, 0, 12)) return false;
    std::uint32_t sfnt = U32(bytes_, 0);
    std::size_t base = 0;
    if (sfnt == 0x74746366u) {

        if (!InRange(bytes_, 0, 16)) return false;
        const std::uint32_t num_fonts = U32(bytes_, 8);
        if (num_fonts == 0 || face_index_ >= num_fonts) return false;
        if (!InRange(bytes_, 12, static_cast<std::size_t>(num_fonts) * 4)) return false;
        base = U32(bytes_, 12 + static_cast<std::size_t>(face_index_) * 4);
        if (!InRange(bytes_, base, 12)) return false;
        sfnt = U32(bytes_, base);
        face_count_ = num_fonts;
    } else if (face_index_ != 0) {
        return false;
    }

    if (sfnt != 0x00010000u && sfnt != 0x74727565u) return false;
    const std::uint16_t num_tables = U16(bytes_, base + 4);
    std::size_t off = base + 12;
    for (std::uint16_t i = 0; i < num_tables; ++i) {
        if (!InRange(bytes_, off, 16)) return false;
        const std::uint32_t tag = U32(bytes_, off);
        const std::uint32_t t_off = U32(bytes_, off + 8);
        const std::uint32_t t_len = U32(bytes_, off + 12);
        auto set = [&](TableRef& t) {
            t.offset = t_off;
            t.length = t_len;
            t.present = true;
        };
        switch (tag) {
            case 0x68656164u: set(head_); break;
            case 0x6D617870u: set(maxp_); break;
            case 0x636D6170u: set(cmap_); break;
            case 0x6C6F6361u: set(loca_); break;
            case 0x676C7966u: set(glyf_); break;
            case 0x686D7478u: set(hmtx_); break;
            case 0x68686561u: set(hhea_); break;
            default: break;
        }
        off += 16;
    }
    if (!head_.present || !maxp_.present || !cmap_.present || !loca_.present ||
        !glyf_.present)
        return false;
    if (!InRange(bytes_, head_.offset, 54) || !InRange(bytes_, maxp_.offset, 6)) return false;
    units_per_em_ = U16(bytes_, head_.offset + 18);
    if (units_per_em_ == 0) return false;
    loca_long_ = S16(bytes_, head_.offset + 50) != 0;
    num_glyphs_ = U16(bytes_, maxp_.offset + 4);
    if (hhea_.present && InRange(bytes_, hhea_.offset, 36)) {
        num_h_metrics_ = U16(bytes_, hhea_.offset + 34);
    }
    ParseCmap();
    return cmap_format_ != 0;
}

void TtfFont::ParseCmap() {
    if (!InRange(bytes_, cmap_.offset, 4)) return;
    const std::uint16_t n = U16(bytes_, cmap_.offset + 2);
    std::uint32_t best4 = 0, best12 = 0;
    for (std::uint16_t i = 0; i < n; ++i) {
        const std::size_t rec = cmap_.offset + 4 + static_cast<std::size_t>(i) * 8;
        if (!InRange(bytes_, rec, 8)) break;
        const std::uint16_t pid = U16(bytes_, rec);
        const std::uint16_t eid = U16(bytes_, rec + 2);
        const std::uint32_t so = U32(bytes_, rec + 4);
        const std::size_t sub = cmap_.offset + so;
        if (!InRange(bytes_, sub, 2)) continue;
        const std::uint16_t fmt = U16(bytes_, sub);
        if (fmt == 12 && (pid == 3 || pid == 0)) {
            if (best12 == 0 || (pid == 3 && eid == 10)) best12 = so;
        } else if (fmt == 4 && (pid == 3 || pid == 0)) {
            if (best4 == 0 || (pid == 3 && eid == 1)) best4 = so;
        }
    }
    if (best12 != 0) {
        cmap_sub_offset_ = best12;
        cmap_format_ = 12;
    } else if (best4 != 0) {
        cmap_sub_offset_ = best4;
        cmap_format_ = 4;
    }
}

std::uint16_t TtfFont::GlyphIndex(char32_t codepoint) const noexcept {
    if (!valid_ || cmap_format_ == 0) return 0;
    const std::size_t sub = cmap_.offset + cmap_sub_offset_;
    if (cmap_format_ == 4) {
        if (codepoint > 0xFFFF) return 0;
        const auto c = static_cast<std::uint16_t>(codepoint);
        if (!InRange(bytes_, sub, 14)) return 0;
        const std::uint16_t seg_x2 = U16(bytes_, sub + 6);
        const std::uint16_t seg = seg_x2 / 2;
        const std::size_t end_arr = sub + 14;
        const std::size_t start_arr = end_arr + seg_x2 + 2;
        const std::size_t delta_arr = start_arr + seg_x2;
        const std::size_t range_arr = delta_arr + seg_x2;
        for (std::uint16_t i = 0; i < seg; ++i) {
            if (!InRange(bytes_, end_arr + static_cast<std::size_t>(i) * 2, 2)) return 0;
            const std::uint16_t end = U16(bytes_, end_arr + static_cast<std::size_t>(i) * 2);
            if (c > end) continue;
            if (!InRange(bytes_, start_arr + static_cast<std::size_t>(i) * 2, 2)) return 0;
            const std::uint16_t start = U16(bytes_, start_arr + static_cast<std::size_t>(i) * 2);
            if (c < start) return 0;
            const std::uint16_t delta = U16(bytes_, delta_arr + static_cast<std::size_t>(i) * 2);
            const std::uint16_t ro = U16(bytes_, range_arr + static_cast<std::size_t>(i) * 2);
            if (ro == 0) return static_cast<std::uint16_t>((c + delta) & 0xFFFF);
            const std::size_t idx_off = range_arr + static_cast<std::size_t>(i) * 2 + ro +
                                        static_cast<std::size_t>(c - start) * 2;
            if (!InRange(bytes_, idx_off, 2)) return 0;
            const std::uint16_t gid = U16(bytes_, idx_off);
            if (gid == 0) return 0;
            return static_cast<std::uint16_t>((gid + delta) & 0xFFFF);
        }
        return 0;
    }

    if (!InRange(bytes_, sub, 16)) return 0;
    const std::uint32_t n_groups = U32(bytes_, sub + 12);
    for (std::uint32_t i = 0; i < n_groups; ++i) {
        const std::size_t g = sub + 16 + static_cast<std::size_t>(i) * 12;
        if (!InRange(bytes_, g, 12)) break;
        const std::uint32_t s = U32(bytes_, g);
        const std::uint32_t e = U32(bytes_, g + 4);
        if (codepoint >= s && codepoint <= e) {
            return static_cast<std::uint16_t>(U32(bytes_, g + 8) + (codepoint - s));
        }
    }
    return 0;
}

bool TtfFont::GlyphOffset(std::uint16_t gid, std::uint32_t* begin, std::uint32_t* end) const {
    if (gid >= num_glyphs_) return false;
    if (loca_long_) {
        const std::size_t off = loca_.offset + static_cast<std::size_t>(gid) * 4;
        if (!InRange(bytes_, off, 8)) return false;
        *begin = U32(bytes_, off);
        *end = U32(bytes_, off + 4);
    } else {
        const std::size_t off = loca_.offset + static_cast<std::size_t>(gid) * 2;
        if (!InRange(bytes_, off, 4)) return false;
        *begin = static_cast<std::uint32_t>(U16(bytes_, off)) * 2;
        *end = static_cast<std::uint32_t>(U16(bytes_, off + 2)) * 2;
    }
    return *end >= *begin;
}

void TtfFont::ParseGlyph(std::uint16_t gid, TtfGlyph* out, int depth) const {
    if (depth > 8) return;
    std::uint32_t gb = 0, ge = 0;
    if (!GlyphOffset(gid, &gb, &ge) || ge <= gb) return;
    const std::size_t g = glyf_.offset + gb;
    if (!InRange(bytes_, g, 10)) return;
    const std::int16_t nc = S16(bytes_, g);
    if (nc >= 0) {

        std::size_t p = g + 10;
        std::vector<std::uint16_t> ends(static_cast<std::size_t>(nc));
        for (int i = 0; i < nc; ++i) {
            if (!InRange(bytes_, p, 2)) return;
            ends[static_cast<std::size_t>(i)] = U16(bytes_, p);
            p += 2;
        }
        if (!InRange(bytes_, p, 2)) return;
        const std::uint16_t instr_len = U16(bytes_, p);
        p += 2 + instr_len;
        const std::uint16_t n_pts = nc > 0 ? static_cast<std::uint16_t>(ends.back() + 1) : 0;
        if (n_pts == 0) return;
        std::vector<std::uint8_t> flags(n_pts);
        std::uint16_t i = 0;
        while (i < n_pts) {
            if (!InRange(bytes_, p, 1)) return;
            const std::uint8_t f = bytes_[p++];
            flags[i++] = f;
            if (f & 0x08) {
                if (!InRange(bytes_, p, 1)) return;
                const std::uint8_t rep = bytes_[p++];
                for (std::uint8_t r = 0; r < rep && i < n_pts; ++r) flags[i++] = f;
            }
        }
        std::vector<int> xs(n_pts), ys(n_pts);
        int x = 0;
        for (std::uint16_t k = 0; k < n_pts; ++k) {
            const std::uint8_t f = flags[k];
            if (f & 0x02) {
                if (!InRange(bytes_, p, 1)) return;
                const int dx = bytes_[p++];
                x += (f & 0x10) ? dx : -dx;
            } else if (!(f & 0x10)) {
                if (!InRange(bytes_, p, 2)) return;
                x += S16(bytes_, p);
                p += 2;
            }
            xs[k] = x;
        }
        int y = 0;
        for (std::uint16_t k = 0; k < n_pts; ++k) {
            const std::uint8_t f = flags[k];
            if (f & 0x04) {
                if (!InRange(bytes_, p, 1)) return;
                const int dy = bytes_[p++];
                y += (f & 0x20) ? dy : -dy;
            } else if (!(f & 0x20)) {
                if (!InRange(bytes_, p, 2)) return;
                y += S16(bytes_, p);
                p += 2;
            }
            ys[k] = y;
        }

        std::uint16_t start = 0;
        for (std::uint16_t ci = 0; ci < static_cast<std::uint16_t>(nc); ++ci) {
            const std::uint16_t end = ends[ci];
            if (end < start) break;
            std::vector<std::pair<double, double>> pts;
            std::vector<bool> on;
            for (std::uint16_t k = start; k <= end; ++k) {
                pts.emplace_back(static_cast<double>(xs[k]), static_cast<double>(ys[k]));
                on.push_back((flags[k] & 0x01) != 0);
            }
            std::vector<std::pair<double, double>> poly;
            const std::size_t n = pts.size();
            int first_on = -1;
            for (std::size_t k = 0; k < n; ++k)
                if (on[k]) {
                    first_on = static_cast<int>(k);
                    break;
                }
            auto P = [&](int k) { return pts[static_cast<std::size_t>((k % static_cast<int>(n) + static_cast<int>(n)) % static_cast<int>(n))]; };
            auto On = [&](int k) { return on[static_cast<std::size_t>((k % static_cast<int>(n) + static_cast<int>(n)) % static_cast<int>(n))]; };
            if (n >= 2) {
                if (first_on < 0) {

                    poly.emplace_back((pts[0].first + pts[n - 1].first) / 2,
                                      (pts[0].second + pts[n - 1].second) / 2);
                    first_on = 0;
                } else {
                    poly.push_back(P(first_on));
                }
                int prev_off = -1;
                for (std::size_t step = 1; step <= n; ++step) {
                    const int k = first_on + static_cast<int>(step);
                    if (On(k)) {
                        if (prev_off >= 0) {
                            const auto po = P(prev_off);
                            const auto pk = P(k);
                            FlattenQuad(poly, po.first, po.second, pk.first, pk.second);
                            prev_off = -1;
                        } else {
                            const auto pk = P(k);
                            poly.push_back(pk);
                        }
                    } else {
                        if (prev_off >= 0) {
                            const auto a = P(prev_off);
                            const auto b = P(k);
                            FlattenQuad(poly, a.first, a.second, (a.first + b.first) / 2,
                                        (a.second + b.second) / 2);
                        }
                        prev_off = k;
                    }
                }
            }
            if (poly.size() >= 2) out->contours.push_back(std::move(poly));
            start = static_cast<std::uint16_t>(end + 1);
        }
        return;
    }

    std::size_t p = g + 10;
    while (true) {
        if (!InRange(bytes_, p, 4)) break;
        const std::uint16_t flags = U16(bytes_, p);
        const std::uint16_t cgid = U16(bytes_, p + 2);
        p += 4;
        const bool words = (flags & 0x0001) != 0;
        const bool xy_args = (flags & 0x0002) != 0;
        int dx = 0, dy = 0;
        if (words) {
            if (!InRange(bytes_, p, 4)) break;
            dx = S16(bytes_, p);
            dy = S16(bytes_, p + 2);
            p += 4;
        } else {
            if (!InRange(bytes_, p, 2)) break;
            dx = static_cast<std::int8_t>(bytes_[p]);
            dy = static_cast<std::int8_t>(bytes_[p + 1]);
            p += 2;
        }
        if (!xy_args) {
            dx = 0;
            dy = 0;
        }
        double a = 1.0, b = 0.0, c = 0.0, d = 1.0;
        if (flags & 0x0008) {
            if (!InRange(bytes_, p, 2)) break;
            a = d = S16(bytes_, p) / 16384.0;
            p += 2;
        } else if (flags & 0x0040) {
            if (!InRange(bytes_, p, 4)) break;
            a = S16(bytes_, p) / 16384.0;
            d = S16(bytes_, p + 2) / 16384.0;
            p += 4;
        } else if (flags & 0x0080) {
            if (!InRange(bytes_, p, 8)) break;
            a = S16(bytes_, p) / 16384.0;
            b = S16(bytes_, p + 2) / 16384.0;
            c = S16(bytes_, p + 4) / 16384.0;
            d = S16(bytes_, p + 6) / 16384.0;
            p += 8;
        }
        TtfGlyph sub;
        ParseGlyph(cgid, &sub, depth + 1);
        for (const auto& poly : sub.contours) {
            std::vector<std::pair<double, double>> tp;
            tp.reserve(poly.size());
            for (const auto& pt : poly) {
                tp.emplace_back(a * pt.first + c * pt.second + dx,
                                b * pt.first + d * pt.second + dy);
            }
            out->contours.push_back(std::move(tp));
        }
        if (!(flags & 0x0020)) break;
    }
}

std::uint16_t TtfFont::AdvanceUnits(char32_t codepoint) const noexcept {
    if (!valid_ || !hmtx_.present || num_h_metrics_ == 0) return 0;
    std::uint16_t gid = GlyphIndex(codepoint);
    if (gid >= num_glyphs_) gid = 0;
    std::uint16_t idx = gid;
    if (idx >= num_h_metrics_) idx = static_cast<std::uint16_t>(num_h_metrics_ - 1);
    const std::size_t off = hmtx_.offset + static_cast<std::size_t>(idx) * 4;
    if (!InRange(bytes_, off, 2)) return 0;
    return U16(bytes_, off);
}

std::int16_t TtfFont::AscenderUnits() const noexcept {
    if (!valid_ || !hhea_.present || !InRange(bytes_, hhea_.offset, 8)) return 0;
    return S16(bytes_, hhea_.offset + 4);
}

std::int16_t TtfFont::DescenderUnits() const noexcept {
    if (!valid_ || !hhea_.present || !InRange(bytes_, hhea_.offset, 8)) return 0;
    return S16(bytes_, hhea_.offset + 6);
}

TtfGlyph TtfFont::Glyph(std::uint16_t glyph_index) const {
    TtfGlyph out;
    if (!valid_ || glyph_index >= num_glyphs_) return out;
    ParseGlyph(glyph_index, &out, 0);
    if (hmtx_.present) {
        std::uint16_t idx = glyph_index;
        if (num_h_metrics_ > 0 && idx >= num_h_metrics_) idx = num_h_metrics_ - 1;
        const std::size_t off = hmtx_.offset + static_cast<std::size_t>(idx) * 4;
        if (InRange(bytes_, off, 2)) out.advance = U16(bytes_, off);
    }
    return out;
}

}
