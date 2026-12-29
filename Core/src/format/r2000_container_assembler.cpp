#include "dwg/core/format/r2000_container_assembler.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <utility>

#include "dwg/core/format/container_r2000.hpp"
#include "dwg/core/format/r2000_second_header.hpp"
#include "dwg/core/format/r2000_stream_rebuild.hpp"
#include "dwg/core/format/r2000_writer.hpp"
#include "dwg/core/io/bit_reader.hpp"

namespace dwg::core::format {
namespace {

bool NameIs(const std::string& name, const char* expected) {
    if (name.size() != std::strlen(expected)) return false;
    for (std::size_t i = 0; i < name.size(); ++i) {
        const char a = name[i] >= 'A' && name[i] <= 'Z' ? static_cast<char>(name[i] - 'A' + 'a')
                                                       : name[i];
        if (a != expected[i]) return false;
    }
    return true;
}

bool TryReadMs(std::span<const std::uint8_t> data, std::size_t pos, std::size_t& consumed,
               std::uint32_t& value);
bool TryUmcLength(std::span<const std::uint8_t> data, std::size_t pos, std::size_t& consumed);

std::array<std::uint64_t, kR2000SecondHeaderHandleCount> CollectControlHandles(
    const R2000AssemblerInput& input) {
    std::map<std::int16_t, std::uint64_t> by_type;
    for (const auto& seg : input.segments) {
        if (seg.kind != R2000AssemblerSegment::Kind::kObjectStream) continue;
        for (const auto& frame : seg.frames) {
            std::size_t ms_len = 0;
            std::uint32_t ms_size = 0;
            if (!TryReadMs(frame.bytes, 0, ms_len, ms_size) || ms_size == 0) continue;
            std::size_t type_pos = ms_len;
            if (IsR2010Plus(input.version)) {
                std::size_t umc_len = 0;
                if (!TryUmcLength(frame.bytes, type_pos, umc_len)) continue;
                type_pos += umc_len;
            }
            try {
                io::BitReader reader(frame.bytes, type_pos);
                const std::int16_t type = IsR2010Plus(input.version) ? reader.ReadBOT()
                                                                     : reader.ReadBS();
                if (!by_type.contains(type)) by_type.emplace(type, frame.handle);
            } catch (const io::BitStreamError&) {
            }
        }
    }
    auto handle_of = [&](std::int16_t type) {
        const auto it = by_type.find(type);
        return it == by_type.end() ? 0u : it->second;
    };
    std::array<std::uint64_t, kR2000SecondHeaderHandleCount> handles{};
    handles[1] = handle_of(0x30);
    handles[2] = handle_of(0x32);
    handles[3] = handle_of(0x34);
    handles[4] = handle_of(0x38);
    handles[5] = handle_of(0x3C);
    handles[6] = handle_of(0x3E);
    handles[7] = handle_of(0x40);
    handles[8] = handle_of(0x42);
    handles[9] = handle_of(0x44);
    handles[10] = handle_of(0x46);
    return handles;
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

bool TryUmcLength(std::span<const std::uint8_t> data, std::size_t pos, std::size_t& consumed) {
    try {
        io::BitReader br(data, pos);
        (void)br.ReadUMC();
        consumed = br.BytePosition() - pos;
        return true;
    } catch (const io::BitStreamError&) {
        return false;
    }
}

void WriteU32Le(std::uint8_t* p, std::uint32_t v) {
    p[0] = static_cast<std::uint8_t>(v & 0xFF);
    p[1] = static_cast<std::uint8_t>((v >> 8) & 0xFF);
    p[2] = static_cast<std::uint8_t>((v >> 16) & 0xFF);
    p[3] = static_cast<std::uint8_t>((v >> 24) & 0xFF);
}

std::uint64_t FrameByteLength(std::span<const std::uint8_t> data, std::size_t ms_start,
                              DwgVersion version, bool* ok) {
    *ok = false;
    std::size_t ms_len = 0;
    std::uint32_t ms_size = 0;
    if (!TryReadMs(data, ms_start, ms_len, ms_size) || ms_size == 0) return 0;
    std::size_t umc_len = 0;
    if (IsR2010Plus(version) && !TryUmcLength(data, ms_start + ms_len, umc_len)) return 0;
    *ok = true;
    return static_cast<std::uint64_t>(ms_len) + umc_len + ms_size + 2;
}

}

std::optional<std::vector<std::uint8_t>> AssembleR2000Container(
    const R2000AssemblerInput& input, Diagnostics& diags) {

    const std::size_t count = input.segments.size();
    std::vector<std::optional<objects::EmittedObjectStream>> emitted(count);
    std::set<std::uint64_t> global_handles;
    for (std::size_t i = 0; i < count; ++i) {
        if (input.segments[i].kind != R2000AssemblerSegment::Kind::kObjectStream) continue;
        emitted[i] = objects::ObjectStreamEmitter::Emit(input.segments[i].frames, input.version,
                                                        diags);
        if (!emitted[i]) return std::nullopt;
        for (const auto& [handle, offset] : emitted[i]->handle_offsets) {
            (void)offset;
            if (!global_handles.insert(handle).second) {
                diags.Warn("R2000 组装: 跨段句柄重复（0x" + std::to_string(handle) + "）");
                return std::nullopt;
            }
        }
    }

    std::size_t locator_count = 0;
    for (const auto& seg : input.segments)
        if (seg.kind == R2000AssemblerSegment::Kind::kLocatorSection) ++locator_count;
    if (locator_count > 0xFF) {
        diags.Warn("R2000 组装: 定位记录超过 255 条");
        return std::nullopt;
    }
    const std::size_t header_size =
        0x15 + 4 + locator_count * 9 + 2 + R2000Writer::kFileHeaderSentinel.size();

    std::size_t pos = header_size;
    std::vector<std::uint32_t> object_bases(count, 0);
    for (std::size_t i = 0; i < count; ++i) {
        const auto& seg = input.segments[i];
        if (seg.address_override) continue;
        if (seg.kind == R2000AssemblerSegment::Kind::kObjectStream) {
            object_bases[i] = static_cast<std::uint32_t>(pos);
            pos += emitted[i]->bytes.size();
        } else {
            pos += seg.data.size();
        }
    }
    if (pos > std::numeric_limits<std::uint32_t>::max()) {
        diags.Warn("R2000 组装: 文件长度越过 32 位地址域");
        return std::nullopt;
    }

    std::vector<std::pair<std::uint64_t, std::uint32_t>> pairs;
    for (std::size_t i = 0; i < count; ++i) {
        if (!emitted[i]) continue;
        for (const auto& [handle, offset] : emitted[i]->handle_offsets) {
            const std::uint64_t absolute = static_cast<std::uint64_t>(object_bases[i]) + offset;
            if (absolute > std::numeric_limits<std::uint32_t>::max()) {
                diags.Warn("R2000 组装: 映射偏移越过 32 位域（h=0x" + std::to_string(handle) +
                           "）");
                return std::nullopt;
            }
            pairs.emplace_back(handle, static_cast<std::uint32_t>(absolute));
        }
    }
    std::uint32_t first_object_offset = 0;
    for (const auto& [handle, offset] : pairs) {
        (void)handle;
        first_object_offset = first_object_offset == 0 ? offset
                                                       : std::min(first_object_offset, offset);
    }

    std::vector<R2000Writer::SectionEntry> entries;
    entries.reserve(input.segments.size() + 1);
    std::optional<std::size_t> second_header_entry;
    auto is_second_header_gap = [](std::span<const std::uint8_t> data) {
        const auto offset = FindR2000SecondHeader(data);
        return offset && *offset == 0;
    };
    for (std::size_t i = 0; i < input.segments.size(); ++i) {
        const auto& seg = input.segments[i];
        if (input.regenerate_second_header && seg.kind == R2000AssemblerSegment::Kind::kGap &&
            is_second_header_gap(seg.data)) {
            if (second_header_entry) {
                diags.Warn("R2000 组装: 发现多枚源 2ndheader 空隙");
                return std::nullopt;
            }
            second_header_entry = entries.size();
            R2000Writer::SectionEntry second;
            second.name = "2ndHeader";
            second.in_locator = false;
            entries.push_back(std::move(second));
            continue;
        }
        R2000Writer::SectionEntry entry;
        entry.name = seg.name;
        entry.record_number = seg.record_number;
        entry.in_locator = seg.kind == R2000AssemblerSegment::Kind::kLocatorSection;
        entry.address_override = seg.address_override;
        if (emitted[i]) {
            entry.data = emitted[i]->bytes;
        } else if (seg.kind == R2000AssemblerSegment::Kind::kGap) {
            entry.data = seg.data;
        } else if (seg.encode_handles) {
            entry.data = EncodeR2000ObjectMap(pairs, true);
        } else {
            entry.data = seg.data;
            if (NameIs(seg.name, "objfreespace") && entry.data.size() >= 20 && !pairs.empty()) {

                WriteU32Le(entry.data.data() + 16, first_object_offset);
            }
        }
        entries.push_back(std::move(entry));
    }

    if (input.regenerate_second_header) {
        std::size_t second_index = second_header_entry.value_or(entries.size());
        if (!second_header_entry) {
            const auto it = std::find_if(entries.begin(), entries.end(), [](const auto& entry) {
                return NameIs(entry.name, "template");
            });
            if (it != entries.end()) second_index = static_cast<std::size_t>(it - entries.begin());
        }
        for (std::size_t i = 0; i < emitted.size(); ++i) {
            if (emitted[i] && i >= second_index) {
                diags.Warn("R2000 组装: 2ndheader 之后仍有对象流段");
                return std::nullopt;
            }
        }
        for (std::string_view required : {"header", "classes", "handles", "auxheader"}) {
            const auto it = std::find_if(entries.begin(), entries.end(), [&](const auto& entry) {
                return NameIs(entry.name, required.data());
            });
            if (it == entries.end() ||
                static_cast<std::size_t>(it - entries.begin()) >= second_index) {
                diags.Warn("R2000 组装: 2ndheader 所需标准节缺失或位置不合（" +
                           std::string(required) + "）");
                return std::nullopt;
            }
        }
        std::vector<R2000SecondHeaderSection> second_sections;
        std::uint64_t second_address = header_size;
        for (std::size_t i = 0; i < second_index; ++i) {
            const auto& entry = entries[i];
            if (entry.data.size() > std::numeric_limits<std::uint32_t>::max()) {
                diags.Warn("R2000 组装: 2ndheader 节长度越过 32 位域");
                return std::nullopt;
            }
            std::uint32_t address = 0;
            if (entry.address_override) {
                address = *entry.address_override;
            } else {
                if (second_address > std::numeric_limits<std::uint32_t>::max()) {
                    diags.Warn("R2000 组装: 2ndheader 节地址越过 32 位域");
                    return std::nullopt;
                }
                address = static_cast<std::uint32_t>(second_address);
                second_address += entry.data.size();
            }
            if (entry.in_locator && entry.record_number >= 0 && entry.record_number <= 5) {
                second_sections.push_back({entry.record_number, entry.name, address,
                                           static_cast<std::uint32_t>(entry.data.size()),
                                           entry.record_number != 3 && entry.record_number != 4});
            }
        }
        if (second_address > std::numeric_limits<std::uint32_t>::max()) {
            diags.Warn("R2000 组装: 2ndheader 自身地址越过 32 位域");
            return std::nullopt;
        }
        auto second = BuildR2000SecondHeader(
            second_sections, static_cast<std::uint32_t>(second_address),
            CollectControlHandles(input));
        if (second_header_entry) {
            entries[*second_header_entry].data = std::move(second);
        } else {
            entries.insert(entries.begin() + static_cast<std::ptrdiff_t>(second_index),
                           {"2ndHeader", std::move(second), 0, false, std::nullopt});
        }
    }

    try {
        return R2000Writer::Build(input.header_head, std::move(entries));
    } catch (const std::exception& ex) {
        diags.Warn(std::string("R2000 组装: 容器落位失败（") + ex.what() + "）");
        return std::nullopt;
    }
}

std::optional<R2000AssemblerInput> DecomposeR2000Container(std::span<const std::uint8_t> file,
                                                           Diagnostics& diags,
                                                           bool regenerate_handles,
                                                           bool regenerate_second_header) {
    auto container = ContainerR2000::TryParse(file, diags);
    if (!container) {
        diags.Warn("R2000 分解: 容器解析失败");
        return std::nullopt;
    }
    const auto& records = container->Records();
    if (records.empty() || file.size() < 0x15) {
        diags.Warn("R2000 分解: 节记录为空或文件头不足 0x15 字节");
        return std::nullopt;
    }
    auto map = container->ObjectMap();
    if (map.empty()) {
        diags.Warn("R2000 分解: 对象映射为空（无对象流可还原）");
        return std::nullopt;
    }
    std::sort(map.begin(), map.end(),
              [](const auto& a, const auto& b) { return a.second < b.second; });

    R2000AssemblerInput input;
    input.version = container->Version();
    input.regenerate_second_header = regenerate_second_header;
    std::copy_n(file.begin(), 0x15, input.header_head.begin());

    std::uint32_t header_end = std::numeric_limits<std::uint32_t>::max();
    for (const auto& r : records) {
        if (r.address == 0 && r.size == 0) continue;
        header_end = std::min(header_end, r.address);
    }
    if (header_end == std::numeric_limits<std::uint32_t>::max() || header_end == 0 ||
        header_end > file.size()) {
        diags.Warn("R2000 分解: 定位节布局不合形");
        return std::nullopt;
    }

    std::vector<const SectionRecord*> ordered;
    ordered.reserve(records.size());
    for (const auto& r : records) ordered.push_back(&r);
    std::sort(ordered.begin(), ordered.end(),
              [](const SectionRecord* a, const SectionRecord* b) {
                  return a->address < b->address;
              });

    for (const auto* r : ordered) {
        if (r->address != 0 || r->size != 0) continue;
        R2000AssemblerSegment seg;
        seg.kind = R2000AssemblerSegment::Kind::kLocatorSection;
        seg.name = r->name;
        seg.record_number = r->number;
        seg.address_override = 0;
        input.segments.push_back(std::move(seg));
    }

    std::size_t map_index = 0;
    const auto push_gap_or_stream =
        [&](std::uint32_t start, std::uint32_t end) -> bool {
        if (end <= start) return true;

        std::size_t first = map_index;
        while (first < map.size() && map[first].second < start) ++first;
        if (first == map.size() || map[first].second >= end) {
            R2000AssemblerSegment seg;
            seg.kind = R2000AssemblerSegment::Kind::kGap;
            seg.name = "Gap@" + std::to_string(start);
            seg.data.assign(file.begin() + start, file.begin() + end);
            input.segments.push_back(std::move(seg));
            return true;
        }

        std::size_t i = first;
        std::uint64_t cursor = start;
        while (i < map.size() && map[i].second < end) {
            if (map[i].second < cursor) {
                diags.Warn("R2000 分解: 映射帧重叠（h=0x" + std::to_string(map[i].first) + "）");
                return false;
            }
            if (map[i].second > cursor) {
                R2000AssemblerSegment hole;
                hole.kind = R2000AssemblerSegment::Kind::kGap;
                hole.name = "ObjFree@" + std::to_string(cursor);
                hole.data.assign(file.begin() + static_cast<std::ptrdiff_t>(cursor),
                                 file.begin() + static_cast<std::ptrdiff_t>(map[i].second));
                input.segments.push_back(std::move(hole));
                cursor = map[i].second;
            }
            R2000AssemblerSegment seg;
            seg.kind = R2000AssemblerSegment::Kind::kObjectStream;
            seg.name = "Objects@" + std::to_string(cursor);
            while (i < map.size() && map[i].second == cursor && cursor < end) {
                bool ok = false;
                const std::uint64_t len = FrameByteLength(file, map[i].second, input.version, &ok);
                if (!ok || len == 0) {
                    diags.Warn("R2000 分解: 映射帧 MS 不可读（h=0x" +
                               std::to_string(map[i].first) + "）");
                    return false;
                }
                if (cursor + len > end) {
                    diags.Warn("R2000 分解: 映射帧越出对象流空隙（h=0x" +
                               std::to_string(map[i].first) + "）");
                    return false;
                }
                objects::ObjectStreamFrame frame;
                frame.handle = map[i].first;
                frame.bytes.assign(file.begin() + static_cast<std::ptrdiff_t>(cursor),
                                   file.begin() + static_cast<std::ptrdiff_t>(cursor + len));
                seg.frames.push_back(std::move(frame));
                cursor += len;
                ++i;
            }
            input.segments.push_back(std::move(seg));
        }
        if (cursor < end) {
            R2000AssemblerSegment hole;
            hole.kind = R2000AssemblerSegment::Kind::kGap;
            hole.name = "ObjFree@" + std::to_string(cursor);
            hole.data.assign(file.begin() + static_cast<std::ptrdiff_t>(cursor),
                             file.begin() + static_cast<std::ptrdiff_t>(end));
            input.segments.push_back(std::move(hole));
        }
        map_index = i;
        return true;
    };

    std::uint64_t prev_end = header_end;
    for (const auto* r : ordered) {
        if (r->address == 0 && r->size == 0) continue;
        if (r->address < prev_end) {
            diags.Warn("R2000 分解: 节 '" + r->name + "' 与前一节重叠");
            return std::nullopt;
        }
        if (r->address > prev_end && !push_gap_or_stream(static_cast<std::uint32_t>(prev_end),
                                                         r->address))
            return std::nullopt;
        const std::uint64_t end = static_cast<std::uint64_t>(r->address) + r->size;
        if (end > file.size()) {
            diags.Warn("R2000 分解: 节 '" + r->name + "' 越出文件界");
            return std::nullopt;
        }
        R2000AssemblerSegment seg;
        seg.kind = R2000AssemblerSegment::Kind::kLocatorSection;
        seg.name = r->name;
        seg.record_number = r->number;
        seg.encode_handles = regenerate_handles && NameIs(r->name, "handles");
        seg.data.assign(file.begin() + static_cast<std::ptrdiff_t>(r->address),
                        file.begin() + static_cast<std::ptrdiff_t>(end));
        input.segments.push_back(std::move(seg));
        prev_end = end;
    }
    if (prev_end < file.size() &&
        !push_gap_or_stream(static_cast<std::uint32_t>(prev_end),
                            static_cast<std::uint32_t>(file.size())))
        return std::nullopt;
    if (map_index != map.size()) {
        diags.Warn("R2000 分解: 有映射帧未落在任何对象流空隙");
        return std::nullopt;
    }
    return input;
}

}
