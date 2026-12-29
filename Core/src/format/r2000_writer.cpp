#include "dwg/core/format/r2000_writer.hpp"

#include <algorithm>
#include <stdexcept>

#include "dwg/core/compression/crc.hpp"
#include "dwg/core/format/container_r2000.hpp"

namespace dwg::core::format {
namespace {

void WriteU16Le(std::uint8_t* p, std::uint16_t v) {
    p[0] = static_cast<std::uint8_t>(v & 0xFF);
    p[1] = static_cast<std::uint8_t>(v >> 8);
}

void WriteU32Le(std::uint8_t* p, std::uint32_t v) {
    p[0] = static_cast<std::uint8_t>(v & 0xFF);
    p[1] = static_cast<std::uint8_t>((v >> 8) & 0xFF);
    p[2] = static_cast<std::uint8_t>((v >> 16) & 0xFF);
    p[3] = static_cast<std::uint8_t>((v >> 24) & 0xFF);
}

}

std::vector<std::uint8_t> R2000Writer::Build(std::span<const std::uint8_t> source_header_head,
                                             std::vector<SectionEntry> sections) {

    std::size_t locator_count = 0;
    for (const auto& s : sections)
        if (s.in_locator) ++locator_count;
    if (locator_count > 0xFF)
        throw std::runtime_error("R2000Writer: 定位记录超过 255 条（盘上 0x15 处 RL 声明 6 条标准形）");

    const std::size_t header_size =
        0x15 + 4 + locator_count * 9 + 2 + kFileHeaderSentinel.size();

    std::vector<std::uint32_t> addresses(sections.size());
    std::size_t pos = header_size;
    for (std::size_t i = 0; i < sections.size(); ++i) {
        if (sections[i].address_override) {
            addresses[i] = *sections[i].address_override;
            continue;
        }
        addresses[i] = static_cast<std::uint32_t>(pos);
        pos += sections[i].data.size();
    }

    std::vector<std::uint8_t> file(pos, 0);

    const std::size_t head_bytes = std::min<std::size_t>(source_header_head.size(), 0x15);
    std::copy_n(source_header_head.begin(), head_bytes, file.begin());

    if (head_bytes > 0x12) {
        file[0x0B] = 0x14;
        file[0x11] = 0x21;
        file[0x12] = 0xF8;
    }

    WriteU32Le(file.data() + 0x15, static_cast<std::uint32_t>(locator_count));

    std::vector<const SectionEntry*> locator;
    locator.reserve(locator_count);
    for (const auto& s : sections)
        if (s.in_locator) locator.push_back(&s);
    std::sort(locator.begin(), locator.end(),
              [](const SectionEntry* a, const SectionEntry* b) {
                  return a->record_number < b->record_number;
              });
    std::size_t rec_pos = 0x19;
    for (const auto* s : locator) {
        const std::size_t i =
            static_cast<std::size_t>(&*s - sections.data());
        auto* p = file.data() + rec_pos;
        p[0] = static_cast<std::uint8_t>(s->record_number);
        WriteU32Le(p + 1, addresses[i]);
        WriteU32Le(p + 5, static_cast<std::uint32_t>(s->data.size()));
        rec_pos += 9;
    }

    const std::uint16_t crc = ComputeCrc16Dwg(
        std::span<const std::uint8_t>(file.data(), rec_pos));
    WriteU16Le(file.data() + rec_pos, crc);
    rec_pos += 2;

    std::copy_n(kFileHeaderSentinel.begin(), kFileHeaderSentinel.size(),
                file.begin() + static_cast<std::ptrdiff_t>(rec_pos));

    for (std::size_t i = 0; i < sections.size(); ++i)
        std::copy_n(sections[i].data.begin(), sections[i].data.size(),
                    file.begin() + static_cast<std::ptrdiff_t>(addresses[i]));
    return file;
}

std::optional<std::vector<std::uint8_t>> R2000Writer::TryRecopy(
    std::span<const std::uint8_t> source, Diagnostics& diags) {
    auto parsed = ContainerR2000::TryParse(source, diags);
    if (!parsed) return std::nullopt;
    const ContainerR2000& container = *parsed;
    if (container.Records().empty()) return std::nullopt;

    std::uint32_t header_end = UINT32_MAX;
    for (const auto& r : container.Records()) {
        if (r.address == 0 && r.size == 0) continue;
        header_end = std::min(header_end, r.address);
    }
    if (header_end == UINT32_MAX || header_end == 0 || header_end > source.size())
        return std::nullopt;

    std::vector<const SectionRecord*> ordered;
    ordered.reserve(container.Records().size());
    for (const auto& r : container.Records()) ordered.push_back(&r);
    std::sort(ordered.begin(), ordered.end(),
              [](const SectionRecord* a, const SectionRecord* b) { return a->address < b->address; });

    std::vector<SectionEntry> entries;
    entries.reserve(ordered.size() * 2 + 1);
    std::uint64_t prev_end = header_end;
    for (const auto* r : ordered) {

        if (r->address == 0 && r->size == 0) {
            SectionEntry empty;
            empty.name = r->name;
            empty.record_number = r->number;
            empty.in_locator = true;
            empty.address_override = 0;
            entries.push_back(std::move(empty));
            continue;
        }
        const std::uint64_t end = static_cast<std::uint64_t>(r->address) + r->size;
        if (r->address > source.size() || end > source.size()) {
            diags.Warn("R2000 recopy: 节 '" + r->name + "' 越出文件界（addr=" +
                           std::to_string(r->address) + " size=" + std::to_string(r->size) + "）",
                       r->address);
            return std::nullopt;
        }
        if (static_cast<std::uint64_t>(r->address) > prev_end) {

            SectionEntry gap;
            gap.name = "Gap@" + std::to_string(prev_end);
            gap.in_locator = false;
            gap.data.assign(source.begin() + static_cast<std::ptrdiff_t>(prev_end),
                            source.begin() + static_cast<std::ptrdiff_t>(r->address));
            entries.push_back(std::move(gap));
        }
        SectionEntry e;
        e.name = r->name;
        e.record_number = r->number;
        e.in_locator = true;
        e.data.assign(source.begin() + static_cast<std::ptrdiff_t>(r->address),
                      source.begin() + static_cast<std::ptrdiff_t>(end));
        entries.push_back(std::move(e));
        prev_end = end;
    }
    if (prev_end < source.size()) {
        SectionEntry tail;
        tail.name = "Tail";
        tail.in_locator = false;
        tail.data.assign(source.begin() + static_cast<std::ptrdiff_t>(prev_end), source.end());
        entries.push_back(std::move(tail));
    }

    const std::size_t head_bytes = std::min<std::size_t>(source.size(), 0x15);
    return Build(source.first(head_bytes), std::move(entries));
}

std::optional<std::vector<std::uint8_t>> R2000Writer::TryBuild(
    std::span<const std::uint8_t> source, Diagnostics& diags) {
    return TryRecopy(source, diags);
}

}
