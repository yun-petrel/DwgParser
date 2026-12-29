#include "dwg/core/objects/handle_map.hpp"

#include <algorithm>

namespace dwg::core::objects {
namespace {

[[nodiscard]] bool ReadUmc(std::span<const std::uint8_t> d, std::size_t end,
                           std::size_t& pos, std::uint64_t& out) {
    std::uint32_t r = 0;
    for (int shift = 0; shift <= 49; shift += 7) {
        if (pos >= end) return false;
        const std::uint8_t b = d[pos++];
        const int bounded = std::min(shift, 24);
        if ((b & 0x80) == 0) {
            r |= static_cast<std::uint32_t>(b) << bounded;
            out = r;
            return true;
        }
        r |= static_cast<std::uint32_t>(b & 0x7F) << bounded;
    }
    out = r;
    return true;
}

[[nodiscard]] bool ReadMc(std::span<const std::uint8_t> d, std::size_t end,
                          std::size_t& pos, std::int64_t& out) {
    std::uint64_t r = 0;
    bool negative = false;
    for (int shift = 0; shift < 35; shift += 7) {
        if (pos >= end) return false;
        std::uint8_t b = d[pos++];
        if ((b & 0x80) == 0) {
            if ((b & 0x40) != 0) {
                negative = true;
                b = static_cast<std::uint8_t>(b & 0xBF);
            }
            r |= static_cast<std::uint64_t>(b) << shift;
            out = negative ? -static_cast<std::int64_t>(r) : static_cast<std::int64_t>(r);
            return true;
        }
        r |= static_cast<std::uint64_t>(b & 0x7F) << shift;
    }
    out = static_cast<std::int64_t>(r);
    return true;
}

}

std::vector<HandleOffset> ParseHandleOffsets(std::span<const std::uint8_t> handles,
                                             Diagnostics& diags) {
    std::vector<HandleOffset> out;
    if (handles.size() < 4) {
        diags.Warn("R2004: AcDb:Handles 节过短，无对象映射");
        return out;
    }

    std::size_t pos = 0;
    int guard = 0;
    int page_index = 0;
    while (pos + 2 <= handles.size() && guard++ < 100000) {

        const std::size_t page_size = (static_cast<std::size_t>(handles[pos]) << 8) | handles[pos + 1];
        pos += 2;

        if (page_size == 0) {
            diags.Warn("R2004: Handles 第 " + std::to_string(page_index) +
                       " 页 page_size=0（剩余 " + std::to_string(handles.size() - pos) +
                       " 字节，已解出 " + std::to_string(out.size()) + " 条），按尾零结束");
            break;
        }
        if (page_size > 2040) {
            diags.Error("R2004: Handles 第 " + std::to_string(page_index) + " 页 page_size=" +
                        std::to_string(page_size) + " 超单页上限 2040，停止解析（已解出 " +
                        std::to_string(out.size()) + " 条）");
            break;
        }
        if (pos + page_size > handles.size()) {
            diags.Warn("R2004: Handles 末页截断（第 " + std::to_string(page_index) + " 页声明 " +
                       std::to_string(page_size) + " 字节，剩余 " +
                       std::to_string(handles.size() - pos) + " 字节，已解出 " +
                       std::to_string(out.size()) + " 条），保留已解前缀");
            break;
        }

        std::uint64_t last_handle = 0;
        std::int64_t last_offset = 0;
        const std::size_t page_end = pos + page_size - 2;
        while (pos < page_end) {
            std::uint64_t handle_delta = 0;
            if (!ReadUmc(handles, page_end, pos, handle_delta)) {
                diags.Warn("R2004: Handles 第 " + std::to_string(page_index) +
                           " 页记录被截断，停止该页");
                break;
            }
            if (handle_delta == 0) break;
            std::int64_t offset_delta = 0;
            if (!ReadMc(handles, page_end, pos, offset_delta)) {
                diags.Warn("R2004: Handles 第 " + std::to_string(page_index) +
                           " 页记录被截断，停止该页");
                break;
            }
            last_handle += handle_delta;
            last_offset += offset_delta;

            if (last_offset <= 0 || last_offset > 0xFFFFFFFFll) {

                diags.Error("R2004: Handles 第 " + std::to_string(page_index) +
                            " 页偏移越值域（handle=0x" + std::to_string(last_handle) + " offset=" +
                            std::to_string(last_offset) + "），跳过该页余项");
                break;
            }
            out.push_back(HandleOffset{last_handle, static_cast<std::uint32_t>(last_offset)});
        }

        pos = std::max(pos, page_end + 2);
        ++page_index;

    }

    if (guard >= 100000) {
        diags.Error("R2004: Handles 页数护栏耗尽（已解出 " + std::to_string(out.size()) +
                    " 条），停止解析");
    }
    if (out.empty()) {
        diags.Warn("R2004: AcDb:Handles 解出的对象映射为空");
    }
    return out;
}

}
