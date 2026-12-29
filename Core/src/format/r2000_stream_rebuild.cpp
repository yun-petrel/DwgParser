#include "dwg/core/format/r2000_stream_rebuild.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include "dwg/core/compression/crc.hpp"
#include "dwg/core/format/container_r2000.hpp"
#include "dwg/core/format/r2000_writer.hpp"

namespace dwg::core::format {
namespace {

void WriteUmc(std::vector<std::uint8_t>& out, std::uint64_t v) {
    std::uint8_t buf[10];
    int n = 0;
    do {
        std::uint8_t b = static_cast<std::uint8_t>(v & 0x7F);
        v >>= 7;
        if (v != 0) b = static_cast<std::uint8_t>(b | 0x80);
        buf[n++] = b;
    } while (v != 0);
    out.insert(out.end(), buf, buf + n);
}

void WriteMc(std::vector<std::uint8_t>& out, std::int64_t value, bool compact) {
    const bool negative = value < 0;
    const std::uint64_t magnitude =
        negative ? static_cast<std::uint64_t>(-(value + 1)) + 1 : static_cast<std::uint64_t>(value);
    int L = 0;
    for (std::uint64_t t = magnitude; t != 0; t >>= 1) ++L;
    int n = 1;
    if (compact) {
        int capacity = 6;
        while (capacity < 64 && magnitude >= (std::uint64_t{1} << capacity)) {
            capacity += 7;
            ++n;
        }
    } else {
        n = L <= 6 ? 1 : 1 + (L + 6) / 7;
    }

    std::uint8_t parts[11] = {};
    std::uint64_t m = magnitude;
    for (int j = 0; j < n; ++j) {
        const int w = j < n - 1 ? 7 : 6;
        parts[j] = static_cast<std::uint8_t>(m & ((1ULL << w) - 1));
        m >>= w;
    }
    for (int j = 0; j < n - 1; ++j) parts[j] = static_cast<std::uint8_t>(parts[j] | 0x80);
    if (negative) parts[n - 1] = static_cast<std::uint8_t>(parts[n - 1] | 0x40);
    out.insert(out.end(), parts, parts + n);
}

bool TryReadMs(std::span<const std::uint8_t> data, std::size_t pos, std::size_t& consumed,
               std::uint32_t& value) {
    std::uint32_t result = 0;
    std::size_t p = pos;
    for (int shift = 0; shift <= 15; shift += 15) {
        if (p + 2 > data.size()) return false;
        const std::uint16_t w = static_cast<std::uint16_t>(data[p] | (data[p + 1] << 8));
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

struct MappedFrame {
    std::uint64_t handle = 0;
    std::uint32_t offset = 0;
    std::uint32_t end = 0;
};

}

std::vector<std::uint8_t> EncodeR2000ObjectMap(
    std::vector<std::pair<std::uint64_t, std::uint32_t>> pairs, bool compact_mc) {

    std::sort(pairs.begin(), pairs.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    pairs.erase(std::unique(pairs.begin(), pairs.end(),
                            [](const auto& a, const auto& b) { return a.first == b.first; }),
                pairs.end());

    pairs.erase(std::remove_if(pairs.begin(), pairs.end(),
                               [](const auto& p) { return p.first == 0; }),
                pairs.end());

    std::vector<std::uint8_t> out;
    std::size_t i = 0;
    while (i < pairs.size()) {

        std::vector<std::uint8_t> page;
        std::uint64_t last_handle = 0;
        std::int64_t last_offset = 0;
        while (i < pairs.size()) {
            const std::uint64_t handle_delta = pairs[i].first - last_handle;
            const std::int64_t offset_delta =
                static_cast<std::int64_t>(pairs[i].second) - last_offset;

            std::vector<std::uint8_t> probe;
            WriteUmc(probe, handle_delta);
            WriteMc(probe, offset_delta, compact_mc);
            if (page.size() + probe.size() > 2036) break;
            WriteUmc(page, handle_delta);
            WriteMc(page, offset_delta, compact_mc);
            last_handle = pairs[i].first;
            last_offset = static_cast<std::int64_t>(pairs[i].second);
            ++i;
        }

        const std::uint16_t page_size = static_cast<std::uint16_t>(page.size() + 2);
        const std::uint8_t size_be[2] = {static_cast<std::uint8_t>(page_size >> 8),
                                         static_cast<std::uint8_t>(page_size & 0xFF)};
        out.push_back(size_be[0]);
        out.push_back(size_be[1]);
        out.insert(out.end(), page.begin(), page.end());

        std::vector<std::uint8_t> crc_buf;
        crc_buf.push_back(size_be[0]);
        crc_buf.push_back(size_be[1]);
        crc_buf.insert(crc_buf.end(), page.begin(), page.end());
        const std::uint16_t crc = ComputeCrc16Dwg(crc_buf);
        out.push_back(static_cast<std::uint8_t>(crc >> 8));
        out.push_back(static_cast<std::uint8_t>(crc & 0xFF));
    }

    const std::uint8_t term[2] = {0x00, 0x02};
    const std::uint16_t term_crc = ComputeCrc16Dwg(std::span<const std::uint8_t>(term, 2));
    out.push_back(term[0]);
    out.push_back(term[1]);
    out.push_back(static_cast<std::uint8_t>(term_crc >> 8));
    out.push_back(static_cast<std::uint8_t>(term_crc & 0xFF));
    return out;
}

std::optional<std::vector<std::uint8_t>> RebuildR2000FileWithFrameReplacements(
    std::span<const std::uint8_t> file,
    const std::vector<R2000FrameReplacement>& replacements,
    Diagnostics& diags,
    const std::vector<std::pair<std::string, std::vector<std::uint8_t>>>* section_replacements) {
    if (file.empty()) {
        diags.Warn("R2000 变长重建: 源文件为空");
        return std::nullopt;
    }
    auto container = ContainerR2000::TryParse(file, diags);
    if (!container) {
        diags.Warn("R2000 变长重建: 容器解析失败");
        return std::nullopt;
    }

    std::vector<MappedFrame> frames;
    frames.reserve(container->ObjectMap().size());
    for (const auto& [handle, offset] : container->ObjectMap()) {
        if (offset == 0 || static_cast<std::uint64_t>(offset) + 2 >= file.size()) continue;
        std::size_t consumed = 0;
        std::uint32_t ms_size = 0;
        if (!TryReadMs(file, offset, consumed, ms_size) || ms_size == 0) {
            diags.Warn("R2000 变长重建: 句柄 0x" + std::to_string(handle) +
                       " 的映射帧 MS 不可读（本刀要求全量映射可定界）");
            return std::nullopt;
        }
        const std::uint64_t end =
            static_cast<std::uint64_t>(offset) + consumed + ms_size + 2;
        if (end > file.size()) {
            diags.Warn("R2000 变长重建: 句柄 0x" + std::to_string(handle) +
                       " 的映射帧越出文件界");
            return std::nullopt;
        }
        frames.push_back({handle, offset, static_cast<std::uint32_t>(end)});
    }
    if (frames.empty()) {
        diags.Warn("R2000 变长重建: 对象映射为空");
        return std::nullopt;
    }
    std::sort(frames.begin(), frames.end(),
              [](const MappedFrame& a, const MappedFrame& b) { return a.offset < b.offset; });

    for (std::size_t i = 1; i < frames.size(); ++i) {
        if (frames[i].offset < frames[i - 1].end) {
            diags.Warn("R2000 变长重建: 映射帧重叠（0x" +
                       std::to_string(frames[i - 1].offset) + "..0x" +
                       std::to_string(frames[i - 1].end) + " 与 0x" +
                       std::to_string(frames[i].offset) + "）——超出本刀射程");
            return std::nullopt;
        }
        if (frames[i].offset > frames[i - 1].end) {
            diags.Warn("R2000 变长重建: 对象流有洞（0x" +
                       std::to_string(frames[i - 1].end) + "..0x" +
                       std::to_string(frames[i].offset) + " 间 " +
                       std::to_string(frames[i].offset - frames[i - 1].end) +
                       " 字节无映射帧）——自由空间非空，超出本刀射程");
            return std::nullopt;
        }
    }

    for (const auto& rep : replacements) {
        const auto it = std::lower_bound(
            frames.begin(), frames.end(), rep.old_offset,
            [](const MappedFrame& f, std::uint32_t off) { return f.offset < off; });
        if (it == frames.end() || it->offset != rep.old_offset) {
            diags.Warn("R2000 变长重建: 替换偏移 0x" + std::to_string(rep.old_offset) +
                       " 不命中任何映射帧");
            return std::nullopt;
        }
        if (rep.bytes.empty()) {
            diags.Warn("R2000 变长重建: 句柄 0x" + std::to_string(it->handle) +
                       " 的替换帧为空");
            return std::nullopt;
        }
    }

    const auto& records = container->Records();
    std::uint32_t header_end = UINT32_MAX;
    for (const auto& r : records) {
        if (r.address == 0 && r.size == 0) continue;
        header_end = std::min(header_end, r.address);
    }
    if (header_end == UINT32_MAX || header_end == 0 || header_end > file.size()) {
        diags.Warn("R2000 变长重建: 定位节布局不合形");
        return std::nullopt;
    }
    std::uint32_t gap_start = header_end;
    std::uint32_t gap_end = static_cast<std::uint32_t>(file.size());
    for (const auto& r : records) {
        if (r.address == 0 && r.size == 0) continue;
        const std::uint32_t end = r.address + r.size;
        if (end <= frames.front().offset) gap_start = std::max(gap_start, end);
        if (r.address >= frames.back().end) gap_end = std::min(gap_end, r.address);
    }
    if (frames.front().offset < gap_start || frames.back().end > gap_end) {
        diags.Warn("R2000 变长重建: 映射帧越出对象流空隙（布局不合形）");
        return std::nullopt;
    }

    std::size_t locator_count = 0;
    for (const auto& r : records) {
        (void)r;
        ++locator_count;
    }
    const std::uint64_t new_header_size =
        0x15 + 4 + locator_count * 9 + 2 + R2000Writer::kFileHeaderSentinel.size();

    std::int64_t base_shift =
        static_cast<std::int64_t>(new_header_size) - static_cast<std::int64_t>(header_end);
    bool object_gap_done = false;

    std::vector<const SectionRecord*> ordered;
    ordered.reserve(records.size());
    for (const auto& r : records) ordered.push_back(&r);
    std::sort(ordered.begin(), ordered.end(),
              [](const SectionRecord* a, const SectionRecord* b) { return a->address < b->address; });

    std::vector<R2000Writer::SectionEntry> entries;
    entries.reserve(ordered.size() * 2 + 1);
    std::vector<std::pair<std::uint64_t, std::uint32_t>> new_map;
    new_map.reserve(frames.size());

    std::int64_t cum = 0;

    std::vector<const R2000FrameReplacement*> rep_by_frame(frames.size(), nullptr);
    for (const auto& rep : replacements) {
        const auto it = std::lower_bound(
            frames.begin(), frames.end(), rep.old_offset,
            [](const MappedFrame& f, std::uint32_t off) { return f.offset < off; });

        if (it == frames.end() || it->offset != rep.old_offset) {
            diags.Warn("R2000 变长重建: 替换偏移 0x" + std::to_string(rep.old_offset) +
                       " 不命中任何映射帧");
            return std::nullopt;
        }
        const std::size_t slot = static_cast<std::size_t>(it - frames.begin());
        if (rep_by_frame[slot] != nullptr) {
            diags.Warn("R2000 变长重建: 句柄 0x" + std::to_string(it->handle) +
                       " 被重复替换");
            return std::nullopt;
        }
        rep_by_frame[slot] = &rep;
    }

    bool overflow = false;
    auto emit_gap = [&](std::uint32_t from, std::uint32_t to) {
        if (from >= to || overflow) return;
        R2000Writer::SectionEntry gap;
        gap.name = "Gap@" + std::to_string(from);
        gap.in_locator = false;
        if (from == gap_start && to == gap_end) {

            const std::size_t pre = frames.front().offset - from;
            gap.data.assign(file.begin() + static_cast<std::ptrdiff_t>(from),
                            file.begin() + static_cast<std::ptrdiff_t>(from + pre));
            for (std::size_t f = 0; f < frames.size(); ++f) {
                const auto& fr = frames[f];
                const std::int64_t new_off =
                    static_cast<std::int64_t>(fr.offset) + base_shift + cum;
                if (new_off < 0 || new_off > 0xFFFFFFFFll) {
                    diags.Warn("R2000 变长重建: 新帧偏移越出 32 位文件界");
                    overflow = true;
                    return;
                }
                new_map.emplace_back(fr.handle, static_cast<std::uint32_t>(new_off));
                if (const auto* rep = rep_by_frame[f]; rep != nullptr) {
                    gap.data.insert(gap.data.end(), rep->bytes.begin(), rep->bytes.end());
                    cum += static_cast<std::int64_t>(rep->bytes.size()) -
                           static_cast<std::int64_t>(fr.end - fr.offset);
                } else {
                    gap.data.insert(gap.data.end(),
                                    file.begin() + static_cast<std::ptrdiff_t>(fr.offset),
                                    file.begin() + static_cast<std::ptrdiff_t>(fr.end));
                }
            }
            const std::size_t post = to - frames.back().end;
            gap.data.insert(gap.data.end(),
                            file.begin() + static_cast<std::ptrdiff_t>(frames.back().end),
                            file.begin() + static_cast<std::ptrdiff_t>(frames.back().end + post));
            object_gap_done = true;
        } else {
            gap.data.assign(file.begin() + static_cast<std::ptrdiff_t>(from),
                            file.begin() + static_cast<std::ptrdiff_t>(to));
        }
        entries.push_back(std::move(gap));
    };

    std::uint64_t prev_end = header_end;
    for (const auto* r : ordered) {
        if (r->address == 0 && r->size == 0) {

            R2000Writer::SectionEntry empty;
            empty.name = r->name;
            empty.record_number = r->number;
            empty.in_locator = true;
            empty.address_override = 0;
            entries.push_back(std::move(empty));
            continue;
        }
        const std::uint64_t end = static_cast<std::uint64_t>(r->address) + r->size;
        if (r->address > file.size() || end > file.size()) {
            diags.Warn("R2000 变长重建: 节 '" + r->name + "' 越出文件界");
            return std::nullopt;
        }
        if (r->address > prev_end) emit_gap(static_cast<std::uint32_t>(prev_end), r->address);
        R2000Writer::SectionEntry e;
        e.name = r->name;
        e.record_number = r->number;
        e.in_locator = true;
        if (r->name == "Handles") {

            if (new_map.size() != frames.size()) overflow = true;
            if (!overflow) e.data = EncodeR2000ObjectMap(new_map);
        } else {

            bool section_replaced = false;
            if (section_replacements != nullptr) {
                for (const auto& [sec_name, sec_bytes] : *section_replacements) {
                    if (sec_name != r->name) continue;
                    if (sec_bytes.empty()) {
                        diags.Warn("R2000 变长重建: 节 '" + r->name +
                                   "' 的替换内容为空——宁拒不写");
                        return std::nullopt;
                    }
                    if (!object_gap_done) {
                        base_shift += static_cast<std::int64_t>(sec_bytes.size()) -
                                      static_cast<std::int64_t>(r->size);
                    }
                    e.data = sec_bytes;
                    section_replaced = true;
                    break;
                }
            }
            if (!section_replaced) {
                e.data.assign(file.begin() + static_cast<std::ptrdiff_t>(r->address),
                              file.begin() + static_cast<std::ptrdiff_t>(end));
            }
            if (r->name == "ObjFreeSpace" && e.data.size() >= 20 && !frames.empty()) {

                const auto old_first = static_cast<std::uint32_t>(
                    e.data[16] | (e.data[17] << 8) | (e.data[18] << 16) |
                    (static_cast<std::uint32_t>(e.data[19]) << 24));
                if (old_first != frames.front().offset) {
                    diags.Warn("R2000 变长重建: ObjFreeSpace 首对象偏移 0x" +
                               std::to_string(old_first) + " 与首帧偏移 0x" +
                               std::to_string(frames.front().offset) +
                               " 不一致——按首帧偏移补丁");
                }
                const auto new_first = static_cast<std::uint32_t>(
                    static_cast<std::int64_t>(frames.front().offset) + base_shift);
                e.data[16] = static_cast<std::uint8_t>(new_first & 0xFF);
                e.data[17] = static_cast<std::uint8_t>((new_first >> 8) & 0xFF);
                e.data[18] = static_cast<std::uint8_t>((new_first >> 16) & 0xFF);
                e.data[19] = static_cast<std::uint8_t>((new_first >> 24) & 0xFF);
            }
        }
        entries.push_back(std::move(e));
        prev_end = end;
    }
    if (prev_end < file.size()) emit_gap(static_cast<std::uint32_t>(prev_end),
                                         static_cast<std::uint32_t>(file.size()));
    if (overflow) {
        diags.Warn("R2000 变长重建: 对象流空隙未被完整走到或新映射不齐（布局不合形）");
        return std::nullopt;
    }

    const std::size_t head_bytes = std::min<std::size_t>(file.size(), 0x15);
    return R2000Writer::Build(file.first(head_bytes), std::move(entries));
}

}

namespace dwg::core::format {

std::optional<std::vector<std::uint8_t>> RebuildR2000FileWithFrameOps(
    std::span<const std::uint8_t> file,
    const std::vector<R2000FrameOp>& ops,
    Diagnostics& diags) {
    if (file.empty()) {
        diags.Warn("R2000 帧级操作重建: 源文件为空");
        return std::nullopt;
    }
    if (ops.empty()) {
        diags.Warn("R2000 帧级操作重建: 操作单为空");
        return std::nullopt;
    }
    auto container = ContainerR2000::TryParse(file, diags);
    if (!container) {
        diags.Warn("R2000 帧级操作重建: 容器解析失败");
        return std::nullopt;
    }

    std::vector<MappedFrame> frames;
    frames.reserve(container->ObjectMap().size());
    for (const auto& [handle, offset] : container->ObjectMap()) {
        if (offset == 0 || static_cast<std::uint64_t>(offset) + 2 >= file.size()) continue;
        std::size_t consumed = 0;
        std::uint32_t ms_size = 0;
        if (!TryReadMs(file, offset, consumed, ms_size) || ms_size == 0) {
            diags.Warn("R2000 帧级操作重建: 句柄 0x" + std::to_string(handle) +
                       " 的映射帧 MS 不可读（本刀要求全量映射可定界）");
            return std::nullopt;
        }
        const std::uint64_t end = static_cast<std::uint64_t>(offset) + consumed + ms_size + 2;
        if (end > file.size()) {
            diags.Warn("R2000 帧级操作重建: 句柄 0x" + std::to_string(handle) +
                       " 的映射帧越出文件界");
            return std::nullopt;
        }
        frames.push_back({handle, offset, static_cast<std::uint32_t>(end)});
    }
    if (frames.empty()) {
        diags.Warn("R2000 帧级操作重建: 对象映射为空");
        return std::nullopt;
    }
    std::sort(frames.begin(), frames.end(),
              [](const MappedFrame& a, const MappedFrame& b) { return a.offset < b.offset; });

    for (std::size_t i = 1; i < frames.size(); ++i) {
        if (frames[i].offset != frames[i - 1].end) {
            diags.Warn("R2000 帧级操作重建: 对象流有洞或帧重叠（0x" +
                       std::to_string(frames[i - 1].end) + " .. 0x" +
                       std::to_string(frames[i].offset) + "）——超出本刀射程");
            return std::nullopt;
        }
    }

    std::vector<const R2000FrameOp*> op_by_frame(frames.size(), nullptr);
    std::uint64_t max_handle = 0;
    for (const auto& f : frames) max_handle = std::max(max_handle, f.handle);
    for (const auto& op : ops) {
        if (op.kind == R2000FrameOp::Kind::kAppend) {
            if (op.bytes.empty() || op.handle == 0 || op.handle <= max_handle) {
                diags.Warn("R2000 帧级操作重建: 追加帧须带非空字节且句柄大于全部既有句柄（尾接）");
                return std::nullopt;
            }
            max_handle = op.handle;
            continue;
        }
        const auto it = std::lower_bound(
            frames.begin(), frames.end(), op.old_offset,
            [](const MappedFrame& f, std::uint32_t off) { return f.offset < off; });
        if (it == frames.end() || it->offset != op.old_offset) {
            diags.Warn("R2000 帧级操作重建: 操作偏移 0x" + std::to_string(op.old_offset) +
                       " 不命中任何映射帧");
            return std::nullopt;
        }
        if (op.kind == R2000FrameOp::Kind::kReplace && op.bytes.empty()) {
            diags.Warn("R2000 帧级操作重建: 句柄 0x" + std::to_string(it->handle) +
                       " 的替换帧为空（删除请用 kDelete）");
            return std::nullopt;
        }
        const std::size_t slot = static_cast<std::size_t>(it - frames.begin());
        if (op_by_frame[slot] != nullptr) {
            diags.Warn("R2000 帧级操作重建: 句柄 0x" + std::to_string(it->handle) +
                       " 被重复操作");
            return std::nullopt;
        }
        op_by_frame[slot] = &op;
    }

    const auto& records = container->Records();
    std::uint32_t header_end = UINT32_MAX;
    for (const auto& r : records) {
        if (r.address == 0 && r.size == 0) continue;
        header_end = std::min(header_end, r.address);
    }
    if (header_end == UINT32_MAX || header_end == 0 || header_end > file.size()) {
        diags.Warn("R2000 帧级操作重建: 定位节布局不合形");
        return std::nullopt;
    }
    std::uint32_t gap_start = header_end;
    std::uint32_t gap_end = static_cast<std::uint32_t>(file.size());
    for (const auto& r : records) {
        if (r.address == 0 && r.size == 0) continue;
        const std::uint32_t end = r.address + r.size;
        if (end <= frames.front().offset) gap_start = std::max(gap_start, end);
        if (r.address >= frames.back().end) gap_end = std::min(gap_end, r.address);
    }
    if (frames.front().offset < gap_start || frames.back().end > gap_end) {
        diags.Warn("R2000 帧级操作重建: 映射帧越出对象流空隙（布局不合形）");
        return std::nullopt;
    }

    const std::size_t locator_count = records.size();
    const std::uint64_t new_header_size =
        0x15 + 4 + locator_count * 9 + 2 + R2000Writer::kFileHeaderSentinel.size();
    const std::int64_t base_shift =
        static_cast<std::int64_t>(new_header_size) - static_cast<std::int64_t>(header_end);

    std::vector<const SectionRecord*> ordered;
    ordered.reserve(records.size());
    for (const auto& r : records) ordered.push_back(&r);
    std::sort(ordered.begin(), ordered.end(),
              [](const SectionRecord* a, const SectionRecord* b) {
                  return a->address < b->address;
              });

    std::vector<R2000Writer::SectionEntry> entries;
    entries.reserve(ordered.size() * 2 + 1);
    std::vector<std::pair<std::uint64_t, std::uint32_t>> new_map;
    new_map.reserve(frames.size() + ops.size());

    std::int64_t cum = 0;
    std::int64_t last_new_end = 0;
    bool overflow = false;
    auto emit_gap = [&](std::uint32_t from, std::uint32_t to) {
        if (from >= to || overflow) return;
        R2000Writer::SectionEntry gap;
        gap.name = "Gap@" + std::to_string(from);
        gap.in_locator = false;
        if (from == gap_start && to == gap_end) {

            const std::size_t pre = frames.front().offset - from;
            gap.data.assign(file.begin() + static_cast<std::ptrdiff_t>(from),
                            file.begin() + static_cast<std::ptrdiff_t>(from + pre));
            for (std::size_t f = 0; f < frames.size(); ++f) {
                const auto& fr = frames[f];
                const std::int64_t new_off =
                    static_cast<std::int64_t>(fr.offset) + base_shift + cum;
                if (new_off < 0 || new_off > 0xFFFFFFFFll) {
                    diags.Warn("R2000 帧级操作重建: 新帧偏移越出 32 位文件界");
                    overflow = true;
                    return;
                }
                last_new_end = new_off;
                const R2000FrameOp* op = op_by_frame[f];
                if (op != nullptr && op->kind == R2000FrameOp::Kind::kDelete) {
                    cum -= static_cast<std::int64_t>(fr.end - fr.offset);
                    continue;
                }
                new_map.emplace_back(fr.handle, static_cast<std::uint32_t>(new_off));
                if (op != nullptr) {
                    gap.data.insert(gap.data.end(), op->bytes.begin(), op->bytes.end());
                    cum += static_cast<std::int64_t>(op->bytes.size()) -
                           static_cast<std::int64_t>(fr.end - fr.offset);
                    last_new_end += static_cast<std::int64_t>(op->bytes.size());
                } else {
                    gap.data.insert(gap.data.end(),
                                    file.begin() + static_cast<std::ptrdiff_t>(fr.offset),
                                    file.begin() + static_cast<std::ptrdiff_t>(fr.end));
                    last_new_end += static_cast<std::int64_t>(fr.end - fr.offset);
                }
            }

            for (const auto& op : ops) {
                if (op.kind != R2000FrameOp::Kind::kAppend) continue;
                if (last_new_end < 0 || last_new_end > 0xFFFFFFFFll) {
                    diags.Warn("R2000 帧级操作重建: 追加帧偏移越出 32 位文件界");
                    overflow = true;
                    return;
                }
                new_map.emplace_back(op.handle, static_cast<std::uint32_t>(last_new_end));
                gap.data.insert(gap.data.end(), op.bytes.begin(), op.bytes.end());
                last_new_end += static_cast<std::int64_t>(op.bytes.size());
            }
            const std::size_t post = to - frames.back().end;
            gap.data.insert(gap.data.end(),
                            file.begin() + static_cast<std::ptrdiff_t>(frames.back().end),
                            file.begin() + static_cast<std::ptrdiff_t>(frames.back().end + post));
        } else {
            gap.data.assign(file.begin() + static_cast<std::ptrdiff_t>(from),
                            file.begin() + static_cast<std::ptrdiff_t>(to));
        }
        entries.push_back(std::move(gap));
    };

    std::uint64_t prev_end = header_end;
    for (const auto* r : ordered) {
        if (r->address == 0 && r->size == 0) {

            R2000Writer::SectionEntry empty;
            empty.name = r->name;
            empty.record_number = r->number;
            empty.in_locator = true;
            empty.address_override = 0;
            entries.push_back(std::move(empty));
            continue;
        }
        const std::uint64_t end = static_cast<std::uint64_t>(r->address) + r->size;
        if (r->address > file.size() || end > file.size()) {
            diags.Warn("R2000 帧级操作重建: 节 '" + r->name + "' 越出文件界");
            return std::nullopt;
        }
        if (r->address > prev_end) emit_gap(static_cast<std::uint32_t>(prev_end), r->address);
        R2000Writer::SectionEntry e;
        e.name = r->name;
        e.record_number = r->number;
        e.in_locator = true;
        if (r->name == "Handles") {

            if (new_map.empty()) {
                diags.Warn("R2000 帧级操作重建: 对象流被删空——至少要保留一枚对象");
                return std::nullopt;
            }
            e.data = EncodeR2000ObjectMap(new_map);
        } else {
            e.data.assign(file.begin() + static_cast<std::ptrdiff_t>(r->address),
                          file.begin() + static_cast<std::ptrdiff_t>(end));
            if (r->name == "ObjFreeSpace" && e.data.size() >= 20 && !new_map.empty()) {

                const auto new_first = new_map.front().second;
                e.data[16] = static_cast<std::uint8_t>(new_first & 0xFF);
                e.data[17] = static_cast<std::uint8_t>((new_first >> 8) & 0xFF);
                e.data[18] = static_cast<std::uint8_t>((new_first >> 16) & 0xFF);
                e.data[19] = static_cast<std::uint8_t>((new_first >> 24) & 0xFF);
            }
        }
        entries.push_back(std::move(e));
        prev_end = end;
    }
    if (prev_end < file.size()) emit_gap(static_cast<std::uint32_t>(prev_end),
                                         static_cast<std::uint32_t>(file.size()));
    if (overflow) {
        diags.Warn("R2000 帧级操作重建: 对象流空隙未被完整走到或新映射不齐（布局不合形）");
        return std::nullopt;
    }

    const std::size_t head_bytes = std::min<std::size_t>(file.size(), 0x15);
    return R2000Writer::Build(file.first(head_bytes), std::move(entries));
}

}
