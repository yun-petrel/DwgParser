#include "dwg/core/format/container_r2000.hpp"

#include <algorithm>
#include <array>

#include "dwg/core/compression/crc.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/byte_reader.hpp"

namespace dwg::core::format {
namespace {

constexpr std::array<std::string_view, 8> kSectionNames{"Header",   "Classes",  "Handles",
                                                        "ObjFreeSpace", "Template", "AuxHeader",
                                                        "Objects",  "AuxData"};

std::uint64_t ReadUmcCapped(std::span<const std::uint8_t> data, std::size_t& pos) {
    std::uint64_t result = 0;
    for (int shift = 0; shift <= 28; shift += 7) {
        if (pos >= data.size()) throw io::BitStreamError("HANDLES: UMC 读到流末");
        const std::uint8_t b = data[pos++];
        result |= static_cast<std::uint64_t>(b & 0x7F) << shift;
        if ((b & 0x80) == 0) return result;
    }
    return 0;
}

std::int64_t ReadMcCapped(std::span<const std::uint8_t> data, std::size_t& pos) {
    std::uint32_t result = 0;
    bool negative = false;
    for (int shift = 0; shift <= 28; shift += 7) {
        if (pos >= data.size()) throw io::BitStreamError("HANDLES: MC 读到流末");
        std::uint8_t b = data[pos++];
        if ((b & 0x80) == 0) {
            if ((b & 0x40) != 0) {
                negative = true;
                b = static_cast<std::uint8_t>(b & 0xBF);
            }
            result |= static_cast<std::uint32_t>(b) << shift;
            return negative ? -static_cast<std::int64_t>(result) : static_cast<std::int64_t>(result);
        }
        result |= static_cast<std::uint32_t>(b & 0x7F) << shift;
    }
    return static_cast<std::int64_t>(result);
}

}

std::optional<ContainerR2000> ContainerR2000::TryParse(std::span<const std::uint8_t> file,
                                                       Diagnostics& diags) {
    if (file.size() < 0x60) {
        diags.Warn("R2000: 文件不足 0x60 字节，无法容纳节定位区");
        return std::nullopt;
    }

    const std::string_view sig(reinterpret_cast<const char*>(file.data()), 6);
    if (ParseVersionSignature(sig) != DwgVersion::kAc1015) {
        diags.Info("R2000: 签名非 AC1015，不走 R2000 容器");
        return std::nullopt;
    }

    ContainerR2000 c;
    c.version_ = DwgVersion::kAc1015;
    if (!c.ParseLocatorRecords(file, diags)) {
        diags.Warn("R2000: 节定位记录不合形");
        return std::nullopt;
    }
    c.BuildSections(file);
    c.ParseObjectMap(file, diags);
    return c;
}

bool ContainerR2000::ParseLocatorRecords(std::span<const std::uint8_t> file,
                                        Diagnostics& diags) {
    io::ByteReader r(file);
    const std::uint16_t count = r.PeekUInt16(0x15);
    if (count < 3 || count > 8) {
        diags.Warn("R2000: 0x15 处节数不合理（" + std::to_string(count) + "）", 0x15);
        return false;
    }

    for (std::uint16_t i = 0; i < count; ++i) {
        const std::size_t pos = 0x19 + static_cast<std::size_t>(i) * 9;
        if (pos + 9 > file.size()) break;
        SectionRecord rec;
        rec.number = file[pos];
        rec.address = r.PeekUInt32(pos + 1);
        rec.size = r.PeekUInt32(pos + 5);
        rec.name = rec.number >= 0 && static_cast<std::size_t>(rec.number) < kSectionNames.size()
                       ? std::string(kSectionNames[static_cast<std::size_t>(rec.number)])
                       : "?";

        if (static_cast<std::uint64_t>(rec.address) + rec.size > file.size()) {
            diags.Warn("R2000: 节 #" + std::to_string(rec.number) + " (" + rec.name +
                           ") 越界",
                       rec.address);
            continue;
        }
        records_.push_back(std::move(rec));
    }
    return records_.size() >= 3;
}

void ContainerR2000::BuildSections(std::span<const std::uint8_t> file) {
    sections_.reserve(records_.size());
    for (const auto& rec : records_) {
        const std::size_t len =
            std::min<std::size_t>(rec.size, file.size() - static_cast<std::size_t>(rec.address));
        Section s(rec.name, rec.address, rec.size, rec.size, false);

        s.SetData(std::vector<std::uint8_t>(file.begin() + static_cast<std::ptrdiff_t>(rec.address),
                                            file.begin() + static_cast<std::ptrdiff_t>(rec.address + len)));
        sections_.push_back(std::move(s));
    }
}

std::optional<SectionRecord> ContainerR2000::FindSection(std::string_view name) const noexcept {
    for (const auto& rec : records_) {
        if (rec.name.size() != name.size()) continue;
        bool same = true;
        for (std::size_t i = 0; i < name.size(); ++i) {
            const char a = rec.name[i];
            const char b = name[i];
            const char la = (a >= 'A' && a <= 'Z') ? static_cast<char>(a - 'A' + 'a') : a;
            const char lb = (b >= 'A' && b <= 'Z') ? static_cast<char>(b - 'A' + 'a') : b;
            if (la != lb) {
                same = false;
                break;
            }
        }
        if (same) return rec;
    }
    return std::nullopt;
}

bool ContainerR2000::ParseObjectMap(std::span<const std::uint8_t> file, Diagnostics& diags) {
    const auto rec = FindSection("Handles");
    if (!rec || rec->size < 4) {
        diags.Warn("R2000: HANDLES 节缺失或过短");
        return false;
    }

    std::size_t pos = rec->address;
    const std::size_t end =
        std::min<std::size_t>(static_cast<std::size_t>(rec->address) + rec->size, file.size());
    int guard = 0;
    int page_index = 0;

    try {
        while (pos + 2 <= end && guard++ < 4096) {
            const std::size_t page_size =
                (static_cast<std::size_t>(file[pos]) << 8) | file[pos + 1];
            pos += 2;

            if (page_size == 0) {
                diags.Warn("R2000: HANDLES 第 " + std::to_string(page_index) +
                           " 页 page_size=0（剩余 " + std::to_string(end - pos) +
                           " 字节，已解出 " + std::to_string(object_map_.size()) +
                           " 条），按尾零结束");
                break;
            }
            if (page_size > 2040) {
                diags.Error("R2000: HANDLES 第 " + std::to_string(page_index) + " 页 page_size=" +
                            std::to_string(page_size) + " 超单页上限 2040，停止解析（已解出 " +
                            std::to_string(object_map_.size()) + " 条）");
                break;
            }
            if (pos + page_size > end) {
                diags.Warn("R2000: HANDLES 末页截断（第 " + std::to_string(page_index) +
                           " 页声明 " + std::to_string(page_size) + " 字节，剩余 " +
                           std::to_string(end - pos) + " 字节，已解出 " +
                           std::to_string(object_map_.size()) + " 条），保留已解前缀");
                break;
            }

            std::uint64_t last_handle = 0;
            std::int64_t last_offset = 0;

            const std::size_t page_end = pos + page_size - 2;
            while (pos < page_end) {
                const std::uint64_t handle_delta = ReadUmcCapped(file, pos);
                if (handle_delta == 0) break;
                const std::int64_t offset_delta = ReadMcCapped(file, pos);
                last_handle += handle_delta;
                last_offset += offset_delta;
                if (last_offset < 0 || static_cast<std::uint64_t>(last_offset) >= file.size()) {
                    diags.Error("R2000: HANDLES 偏移越界（handle=" + std::to_string(last_handle) +
                                " offset=" + std::to_string(last_offset) + "），停止该页");
                    break;
                }
                object_map_.emplace_back(last_handle, static_cast<std::uint32_t>(last_offset));
            }
            pos = page_end + 2;
            ++page_index;
        }
    } catch (const io::BitStreamError& ex) {

        diags.Warn(std::string("R2000: HANDLES 在 ") + std::to_string(object_map_.size()) +
                   " 条映射后中止（" + ex.what() + "）");
    }

    if (guard >= 4096) {

        diags.Warn(std::string("R2000: HANDLES 4096 页护栏耗尽，映射在 ") +
                   std::to_string(object_map_.size()) + " 条后截断");
    }

    if (object_map_.empty()) {
        diags.Warn("R2000: HANDLES 解出的对象映射为空");
        return false;
    }
    return true;
}

}
