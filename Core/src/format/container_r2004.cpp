#include "dwg/core/format/container_r2004.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <unordered_map>

#include "dwg/core/compression/rs_decoder.hpp"

namespace dwg::core::format {
namespace {

constexpr std::uint32_t kSystemSectionType = 0x41630E3B;
constexpr std::uint32_t kInfoSectionType = 0x4163003B;
constexpr std::uint32_t kPageMaskSeed = 0x4164536B;
constexpr std::size_t kDecryptBlockSize = 0x6C;

std::uint32_t ReadU32(std::span<const std::uint8_t> d, std::size_t off) noexcept {
    if (off + 4 > d.size()) return 0;
    return static_cast<std::uint32_t>(d[off]) | (static_cast<std::uint32_t>(d[off + 1]) << 8) |
           (static_cast<std::uint32_t>(d[off + 2]) << 16) |
           (static_cast<std::uint32_t>(d[off + 3]) << 24);
}

std::uint64_t ReadU64(std::span<const std::uint8_t> d, std::size_t off) noexcept {
    if (off + 8 > d.size()) return 0;
    const std::uint64_t lo = ReadU32(d, off);
    const std::uint64_t hi = ReadU32(d, off + 4);
    return lo | (hi << 32);
}

std::int32_t ReadI32(std::span<const std::uint8_t> d, std::size_t off) noexcept {
    return static_cast<std::int32_t>(ReadU32(d, off));
}

std::int64_t ReadI64(std::span<const std::uint8_t> d, std::size_t off) noexcept {
    return static_cast<std::int64_t>(ReadU64(d, off));
}

std::string ReadAscii(std::span<const std::uint8_t> d, std::size_t off, std::size_t len) {
    if (off >= d.size()) return {};
    const std::size_t n = std::min(len, d.size() - off);
    std::string s(reinterpret_cast<const char*>(d.data() + off), n);
    while (!s.empty() && s.back() == '\0') s.pop_back();
    return s;
}

}

std::optional<ContainerR2004> ContainerR2004::TryParse(std::span<const std::uint8_t> file,
                                                        DwgVersion version, Diagnostics& diags) {
    ContainerR2004 c;
    c.version_ = version;
    if (!c.DecryptHeader(file, diags)) return std::nullopt;
    if (!c.ReadSectionPageMap(file, diags)) return std::nullopt;
    if (!c.ReadSectionInfo(file, diags)) return std::nullopt;
    c.AssembleSections(file, diags);
    return c;
}

bool ContainerR2004::DecryptHeader(std::span<const std::uint8_t> file, Diagnostics& diags) {
    if (file.size() < 0x80 + kDecryptBlockSize) {
        diags.Warn("R2004: 文件不足以容纳加密二级头", 0x80);
        return false;
    }

    std::array<std::uint8_t, kDecryptBlockSize> dec{};
    std::uint32_t rseed = 1;
    for (std::size_t i = 0; i < dec.size(); ++i) {
        rseed = static_cast<std::uint32_t>(static_cast<std::uint64_t>(rseed) * 0x343FD + 0x269EC3);
        dec[i] = static_cast<std::uint8_t>(file[0x80 + i] ^ (rseed >> 16));
    }

    const std::string id = ReadAscii(dec, 0, 11);
    header_.id_string = id;
    header_.last_section_id = ReadU32(dec, 0x28);
    header_.last_section_address = ReadU64(dec, 0x2C);
    header_.second_header_address = ReadU64(dec, 0x34);
    header_.num_sections = ReadU32(dec, 0x40);
    header_.section_map_id = ReadU32(dec, 0x50);
    header_.section_map_address = ReadU64(dec, 0x54);
    header_.section_info_id = ReadU32(dec, 0x5C);
    header_.section_array_size = ReadU32(dec, 0x60);

    header_.valid = id.rfind("AcFssFcA", 0) == 0;

    if (!header_.valid) {
        diags.Warn("R2004: 二级头解密失败（魔数不匹配）", 0x80);
        return false;
    }
    return true;
}

bool ContainerR2004::ReadSectionPageMap(std::span<const std::uint8_t> file, Diagnostics& diags) {
    const std::uint64_t map_addr = header_.section_map_address;
    if (map_addr > file.size() || file.size() - map_addr < 0x120) {
        diags.Warn("R2004: 节页图地址越界", map_addr);
        return false;
    }

    const std::size_t map_header = static_cast<std::size_t>(map_addr) + 0x100;
    const std::uint32_t stype = ReadU32(file, map_header);
    if (stype != kSystemSectionType) {
        diags.Warn("R2004: 节页图类型码不匹配", map_header);
        return false;
    }
    const std::uint32_t dec_size = ReadU32(file, map_header + 4);
    const std::uint32_t comp_size = ReadU32(file, map_header + 8);
    const std::uint32_t comp_type = ReadU32(file, map_header + 12);

    if (comp_size == 0 || map_header + 0x14 + comp_size > file.size()) {
        diags.Warn("R2004: 节页图压缩尺寸越界", map_header);
        return false;
    }
    if (dec_size == 0 || dec_size > static_cast<std::uint32_t>(compression::kMaxReasonableSize)) {
        diags.Warn("R2004: 节页图解压尺寸不合理", map_header);
        return false;
    }

    std::vector<std::uint8_t> map_data;
    const auto payload = file.subspan(map_header + 0x14, comp_size);
    if (comp_type == 2 || comp_type == 4) {
        const auto decoded = compression::TryDecompress(payload, dec_size);
        if (!decoded) {
            diags.Warn("R2004: 节页图解压失败", map_header);
            return false;
        }
        map_data = *decoded;
    } else if ((comp_type == 0 || comp_type == 1) && comp_size == dec_size) {

        map_data.assign(payload.begin(), payload.end());
        map_data.resize(dec_size, 0);
    } else {

        diags.Error("R2004: 节页图压缩类型未知或不自洽（comp_type=" + std::to_string(comp_type) +
                        " comp_size=" + std::to_string(comp_size) +
                        " dec_size=" + std::to_string(dec_size) + "）",
                    map_header);
        return false;
    }

    std::uint64_t addr = 0x100;
    std::size_t pos = 0;
    while (pos + 8 <= map_data.size()) {
        const int number = ReadI32(map_data, pos);
        const std::uint32_t size = ReadU32(map_data, pos + 4);
        pos += 8;
        const bool counts = number <= static_cast<int>(header_.section_array_size);
        if (number < 0) {
            if (counts) addr += size;
            pos += 16;
            continue;
        }
        if (!counts) continue;
        page_map_.push_back(PageMapEntry{number, size, addr});
        addr += size;
    }

    if (page_map_.empty()) {
        diags.Warn("R2004: 节页图为空");
        return false;
    }
    return true;
}

bool ContainerR2004::ReadSectionInfo(std::span<const std::uint8_t> file, Diagnostics& diags) {

    const PageMapEntry* info_entry = nullptr;
    for (const auto& e : page_map_) {
        if (e.number == static_cast<int>(header_.section_info_id)) {
            info_entry = &e;
            break;
        }
    }
    if (info_entry == nullptr || info_entry->address > file.size() ||
        file.size() - info_entry->address < 24) {
        diags.Warn("R2004: 节信息页缺失或越界");
        return false;
    }

    const std::size_t info_pos = static_cast<std::size_t>(info_entry->address);
    if (ReadU32(file, info_pos) != kInfoSectionType) {
        diags.Warn("R2004: 节信息类型码不匹配", info_pos);
        return false;
    }
    const std::uint32_t dec_size = ReadU32(file, info_pos + 4);
    const std::uint32_t comp_size = ReadU32(file, info_pos + 8);
    if (comp_size == 0 || info_pos + 0x14 + comp_size > file.size()) {
        diags.Warn("R2004: 节信息压缩尺寸越界", info_pos);
        return false;
    }
    if (dec_size == 0 || dec_size > static_cast<std::uint32_t>(compression::kMaxReasonableSize)) {
        diags.Warn("R2004: 节信息解压尺寸不合理", info_pos);
        return false;
    }

    const auto payload = file.subspan(info_pos + 0x14, comp_size);
    const auto decoded = compression::TryDecompress(payload, dec_size);
    if (!decoded) {
        diags.Warn("R2004: 节信息解压失败", info_pos);
        return false;
    }
    const auto& info = *decoded;
    if (info.size() < 20) {
        diags.Warn("R2004: 节信息缓冲过短");
        return false;
    }

    const std::uint32_t num_descriptions = ReadU32(info, 0);
    if (num_descriptions == 0 || num_descriptions > 4096) {
        diags.Warn("R2004: 节描述项数不合理（" + std::to_string(num_descriptions) + "）");
        return false;
    }

    std::size_t rec = 20;
    for (std::uint32_t i = 0; i < num_descriptions; ++i) {
        if (rec + 96 > info.size()) {
            diags.Warn("R2004: 节信息描述项被截断（已读 " + std::to_string(i) + "/" +
                       std::to_string(num_descriptions) + " 项，偏移 " + std::to_string(rec) +
                       " 不足 96 字节），停止解析描述项");
            break;
        }
        SectionDescriptor d;
        d.total_decompressed_size = ReadI64(info, rec);
        const std::uint32_t num_pages = ReadU32(info, rec + 8);
        d.max_decompressed_page_size = ReadU32(info, rec + 12);
        d.unknown = ReadU32(info, rec + 16);
        d.compression_flag = static_cast<int>(ReadU32(info, rec + 20));
        d.type_id = static_cast<int>(ReadU32(info, rec + 24));
        d.encrypted = ReadU32(info, rec + 28);

        std::size_t name_len = 0;
        while (name_len < 64 && info[rec + 32 + name_len] != 0) ++name_len;
        d.name.assign(reinterpret_cast<const char*>(info.data() + rec + 32), name_len);
        rec += 96;

        if (num_pages <= 1'000'000) {
            for (std::uint32_t p = 0; p < num_pages; ++p) {
                if (rec + 16 > info.size()) {
                    diags.Warn("R2004: 节描述 " + d.name + " 页记录被截断（已读 " +
                               std::to_string(p) + "/" + std::to_string(num_pages) +
                               " 条，偏移 " + std::to_string(rec) + " 不足 16 字节），停止该节页记录");
                    break;
                }
                const int page_number = ReadI32(info, rec);
                const std::uint32_t page_size = ReadU32(info, rec + 4);

                const std::uint64_t start_offset = ReadU64(info, rec + 8);
                rec += 16;
                if (page_number < 0) {
                    diags.Warn("R2004: 节 " + d.name + " 含负页号记录，跳过该页项");
                    continue;
                }
                d.pages.push_back(Page{page_number, page_size,
                                       static_cast<std::uint32_t>(std::min<std::uint64_t>(
                                           start_offset, 0xFFFFFFFFull))});
            }
        } else {

            diags.Warn("R2004: 节描述 " + d.name + " num_pages=" + std::to_string(num_pages) +
                       " 超上限 1000000，跳过其页记录");
            break;
        }

        if (d.name.empty() && d.pages.empty() && d.total_decompressed_size == 0) {
            continue;
        }
        descriptors_.push_back(std::move(d));
    }

    if (descriptors_.empty()) {
        diags.Warn("R2004: 未解析出任何节描述");
        return false;
    }
    return true;
}

void ContainerR2004::AssembleSections(std::span<const std::uint8_t> file, Diagnostics& diags) {

    std::unordered_map<int, std::uint64_t> page_addr;
    page_addr.reserve(page_map_.size());
    for (const auto& e : page_map_) page_addr.emplace(e.number, e.address);

    sections_.reserve(descriptors_.size());
    for (const auto& d : descriptors_) {
        Section s(d.name, 0, 0, static_cast<std::uint32_t>(std::max<std::int64_t>(
                                    d.total_decompressed_size, 0)),
                  d.compression_flag != 0);

        if (d.pages.empty() || d.max_decompressed_page_size == 0) {
            if (d.pages.empty()) {

                diags.Warn("R2004: 节 " + d.name + " 无页或页尺寸为 0");
                sections_.push_back(std::move(s));
            } else {

                diags.Error("R2004: 节 " + d.name + " 页尺寸为 0（有页），跳过该节装配");
            }
            continue;
        }

        const std::int64_t capacity =
            std::max<std::int64_t>(d.total_decompressed_size,
                                   static_cast<std::int64_t>(d.pages.size()) *
                                       static_cast<std::int64_t>(d.max_decompressed_page_size));
        if (capacity <= 0 || capacity > compression::kMaxReasonableSize) {
            diags.Warn("R2004: 节 " + d.name + " 容量不合理");
            sections_.push_back(std::move(s));
            continue;
        }

        if (d.compression_flag != 1 && d.compression_flag != 2) {
            diags.Error("R2004: 节 " + d.name + " compression_flag 未知（" +
                        std::to_string(d.compression_flag) + "），跳过该节装配");
            continue;
        }

        std::vector<std::uint8_t> buffer(static_cast<std::size_t>(capacity), 0);
        for (const auto& page : d.pages) {
            const std::string where =
                "R2004: 节 " + d.name + " 第 " + std::to_string(page.number) + " 页";

            const auto it = page_addr.find(page.number);
            if (it == page_addr.end()) {
                diags.Error(where + " 页号不在页表中，跳过该页");
                continue;
            }
            const std::uint64_t addr = it->second;
            if (addr > file.size() || file.size() - addr < 32) {
                diags.Error(where + " 盘上地址越界（addr=" + std::to_string(addr) +
                            "，文件长 " + std::to_string(file.size()) + "），跳过该页");
                continue;
            }

            const std::uint32_t mask = kPageMaskSeed ^ static_cast<std::uint32_t>(addr);
            const std::uint32_t data_size = ReadU32(file, static_cast<std::size_t>(addr) + 8) ^ mask;
            const std::uint32_t page_size = ReadU32(file, static_cast<std::size_t>(addr) + 12) ^ mask;
            const std::uint32_t start_offset =
                ReadU32(file, static_cast<std::size_t>(addr) + 16) ^ mask;

            if (start_offset >= capacity) {
                diags.Error(where + " 节内偏移越界（start_offset=" +
                            std::to_string(start_offset) + "，容量 " + std::to_string(capacity) +
                            "），跳过该页");
                continue;
            }
            const std::size_t room = capacity - static_cast<std::size_t>(start_offset);
            if (room == 0) {
                diags.Error(where + " 节内剩余容量为 0，跳过该页");
                continue;
            }

            const std::size_t payload = static_cast<std::size_t>(addr) + 32;
            if (payload >= file.size()) {
                diags.Error(where + " 页载荷起点越出文件（payload=" + std::to_string(payload) +
                            "），跳过该页");
                continue;
            }

            const std::size_t expected = [&]() -> std::size_t {
                std::size_t n = room;
                if (d.max_decompressed_page_size > 0)
                    n = std::min<std::size_t>(n, d.max_decompressed_page_size);
                if (d.total_decompressed_size > 0) {
                    const std::size_t total =
                        static_cast<std::size_t>(d.total_decompressed_size);
                    n = std::min<std::size_t>(
                        n, total > static_cast<std::size_t>(start_offset)
                               ? total - static_cast<std::size_t>(start_offset)
                               : 0);
                }
                return n;
            }();

            if (d.compression_flag == 2) {

                const std::size_t src_len =
                    std::min<std::size_t>(page.compressed_size, file.size() - payload);
                if (src_len == 0) {
                    diags.Error(where + " 压缩页 src_len=0（compressed_size=" +
                                std::to_string(page.compressed_size) + "），跳过该页");
                    continue;
                }
                const auto decoded = compression::TryDecompressSection(
                    file.subspan(payload, src_len), room);
                if (!decoded) {
                    diags.Error(where + " LZ77 解压失败（src_len=" + std::to_string(src_len) +
                                "），跳过该页");
                    continue;
                }
                if (!decoded->completed) {

                    diags.Error(where + " 解压未正常结束（残段），跳过该页");
                    continue;
                }

                const std::size_t take =
                    std::min<std::size_t>(decoded->output.size(), room);

                if (take < expected) {
                    diags.Warn("R2004: 节 " + d.name + " 第 " +
                               std::to_string(page.number) + " 页短解 " +
                               std::to_string(take) + "/" + std::to_string(expected) +
                               " 字节（尾部被零填充）");
                }
                if (take > 0)
                    std::memcpy(buffer.data() + start_offset, decoded->output.data(), take);
            } else {

                const std::size_t count = std::min<std::size_t>(
                    std::min<std::size_t>(std::min<std::size_t>(data_size, page_size), room),
                    file.size() - payload);

                const std::size_t want_decl = std::min<std::size_t>(data_size, expected);
                if (count < want_decl) {
                    diags.Error(where + " 原始页数据被截断（可读 " + std::to_string(count) +
                                " / 声明 " + std::to_string(want_decl) + "），跳过该页");
                    continue;
                }
                if (count > 0) std::memcpy(buffer.data() + start_offset, file.data() + payload, count);
            }
        }

        const std::size_t final_len =
            (d.total_decompressed_size > 0 &&
             d.total_decompressed_size <= static_cast<std::int64_t>(buffer.size()))
                ? static_cast<std::size_t>(d.total_decompressed_size)
                : buffer.size();
        buffer.resize(final_len);
        s.SetData(std::move(buffer));
        sections_.push_back(std::move(s));
    }
}

const Section* ContainerR2004::FindSection(std::string_view name) const noexcept {
    for (const auto& s : sections_) {
        if (s.Name().size() != name.size()) continue;
        bool same = true;
        for (std::size_t i = 0; i < name.size(); ++i) {
            char a = s.Name()[i];
            char b = name[i];
            if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
            if (a != b) {
                same = false;
                break;
            }
        }
        if (same) return &s;
    }
    return nullptr;
}

}
