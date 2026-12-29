#include <algorithm>
#include <cstdint>
#include <functional>
#include <iostream>
#include <set>
#include <span>
#include <utility>
#include <vector>

#include "dwg/core/compression/crc.hpp"
#include "edit_ops_apply_internal.hpp"

namespace dwg::api {

std::optional<std::vector<std::uint8_t>> RewriteHandles(
    std::span<const std::uint8_t> section,
    const std::function<std::int64_t(std::uint64_t)>& map_offset,
    const std::vector<std::pair<std::uint64_t, std::uint64_t>>& extra,
    const std::set<std::uint64_t>& skip_handles) {

    std::vector<std::vector<std::pair<std::uint64_t, std::uint64_t>>> pages;
    std::vector<std::size_t> src_counts;
    std::size_t pos = 0;
    int guard = 0;
    while (pos + 2 <= section.size() && guard++ < 100000) {
        const std::size_t page_size =
            (static_cast<std::size_t>(section[pos]) << 8) | section[pos + 1];
        if (page_size == 0 || page_size > 2040 || pos + 2 + page_size > section.size()) break;
        const std::size_t page_end = pos + page_size;
        std::vector<std::pair<std::uint64_t, std::uint64_t>> recs;
        std::size_t p = pos + 2;
        std::uint64_t handle = 0;
        std::uint64_t offset = 0;
        while (p < page_end) {

            std::uint64_t hd = 0;
            bool ok = false;
            std::uint32_t r = 0;
            int shift = 0;
            for (; shift <= 49; shift += 7) {
                if (p >= page_end) break;
                const std::uint8_t b = section[p++];
                const int bounded = std::min(shift, 24);
                if ((b & 0x80) == 0) {
                    r |= static_cast<std::uint32_t>(b) << bounded;
                    hd = r;
                    ok = true;
                    break;
                }
                r |= static_cast<std::uint32_t>(b & 0x7F) << bounded;
            }
            if (!ok || hd == 0) break;

            std::int64_t od = 0;
            std::uint64_t u = 0;
            bool negative = false;
            ok = false;
            for (int s2 = 0; s2 < 35; s2 += 7) {
                if (p >= page_end) break;
                std::uint8_t b = section[p++];
                if ((b & 0x80) == 0) {
                    if ((b & 0x40) != 0) { negative = true; b = static_cast<std::uint8_t>(b & 0xBF); }
                    u |= static_cast<std::uint64_t>(b) << s2;
                    od = negative ? -static_cast<std::int64_t>(u) : static_cast<std::int64_t>(u);
                    ok = true;
                    break;
                }
                u |= static_cast<std::uint64_t>(b & 0x7F) << s2;
            }
            if (!ok) break;
            handle += hd;
            offset = static_cast<std::uint64_t>(static_cast<std::int64_t>(offset) + od);
            recs.emplace_back(handle, offset);
        }
        src_counts.push_back(recs.size());
        pages.push_back(std::move(recs));
        pos = page_end + 2;
    }
    if (pages.empty()) return std::nullopt;

    if (!extra.empty()) {
        std::size_t target = pages.size();
        for (std::size_t i = pages.size(); i-- > 0;) {
            if (!pages[i].empty()) { target = i; break; }
        }
        if (target == pages.size()) return std::nullopt;
        auto& page = pages[target];
        std::uint64_t last_handle = page.back().first;
        for (const auto& [h, off] : extra) {
            if (h <= last_handle) {
                std::cerr << "  [rw-diag] extra h=" << h
                          << " <= page last_handle=" << last_handle
                          << " (page entries=" << page.size() << ")\n";
                return std::nullopt;
            }
            page.emplace_back(h, off);
            last_handle = h;
        }
    }

    std::vector<std::uint8_t> out;
    const auto append_umc = [](std::vector<std::uint8_t>& buf, std::uint64_t v) {
        while (v >= 0x80) {
            buf.push_back(static_cast<std::uint8_t>((v & 0x7F) | 0x80));
            v >>= 7;
        }
        buf.push_back(static_cast<std::uint8_t>(v));
    };
    const auto append_mc = [](std::vector<std::uint8_t>& buf, std::int64_t v) {
        const bool neg = v < 0;
        std::uint64_t u = neg ? static_cast<std::uint64_t>(-v) : static_cast<std::uint64_t>(v);

        std::uint8_t groups[10];
        int n = 0;
        while (u >= 0x40) {
            groups[n++] = static_cast<std::uint8_t>((u & 0x7F) | 0x80);
            u >>= 7;
        }
        groups[n++] = static_cast<std::uint8_t>(neg ? (u | 0x40) : u);
        for (int i = 0; i < n; ++i) buf.push_back(groups[i]);
    };
    constexpr std::size_t kMaxPageData = 2038;
    std::size_t page_index = 0;
    for (const auto& recs : pages) {
        const std::size_t src_count = page_index < src_counts.size() ? src_counts[page_index] : 0;
        ++page_index;
        std::vector<std::uint8_t> records;
        std::uint64_t last_handle = 0;
        std::int64_t last_new_offset = 0;
        const auto flush_page = [&]() {
            const std::size_t new_page_size = records.size() + 2;
            out.push_back(static_cast<std::uint8_t>((new_page_size >> 8) & 0xFF));
            out.push_back(static_cast<std::uint8_t>(new_page_size & 0xFF));
            out.insert(out.end(), records.begin(), records.end());
            const std::uint16_t crc = core::ComputeCrc16Dwg(std::span<const std::uint8_t>(
                out.data() + (out.size() - records.size() - 2), records.size() + 2));
            out.push_back(static_cast<std::uint8_t>((crc >> 8) & 0xFF));
            out.push_back(static_cast<std::uint8_t>(crc & 0xFF));
            records.clear();
        };
        std::size_t rec_index = 0;
        for (const auto& [h, old_off] : recs) {
            const bool is_extra = rec_index >= src_count;
            ++rec_index;
            if (skip_handles.count(h) != 0) continue;

            const std::uint64_t new_off = static_cast<std::uint64_t>(
                is_extra ? old_off : map_offset(old_off));
            std::vector<std::uint8_t> one;
            append_umc(one, h - last_handle);
            append_mc(one, static_cast<std::int64_t>(new_off) - last_new_offset);
            if (records.size() + one.size() > kMaxPageData) flush_page();
            if (records.empty()) {
                last_handle = 0;
                last_new_offset = 0;
                append_umc(records, h);
                append_mc(records, static_cast<std::int64_t>(new_off));
            } else {
                records.insert(records.end(), one.begin(), one.end());
            }
            last_handle = h;
            last_new_offset = static_cast<std::int64_t>(new_off);
        }
        flush_page();
    }
    return out;
}

}
