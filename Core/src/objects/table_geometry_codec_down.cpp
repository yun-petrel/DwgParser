#include <cmath>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/format/target_shape.hpp"
#include "dwg/core/objects/entity_common_section.hpp"
#include "dwg/core/objects/handle_stream_writer.hpp"
#include "dwg/core/objects/table_geometry_codec.hpp"
#include "table_geometry_codec_detail.hpp"

namespace dwg::core::objects {
namespace {

constexpr std::int16_t kTableDownFlagForTableValue = 22;
constexpr std::uint32_t kTableDownCellOverrideContentFormat = 0x40000;
constexpr std::uint32_t kTableDownDefaultValueFormatFlags = 3;
constexpr std::uint32_t kTableDownTextValueFormatFlags = 4;

std::string Utf16LeToUtf8(const std::vector<std::uint8_t>& bytes) {
    std::string out;
    const std::size_t units = bytes.size() / 2;
    auto append = [&out](std::uint32_t cp) {
        if (cp < 0x80) {
            out.push_back(static_cast<char>(cp));
        } else if (cp < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp < 0x10000) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    };
    for (std::size_t i = 0; i < units; ++i) {
        std::uint32_t cu = static_cast<std::uint32_t>(bytes[i * 2]) |
                           (static_cast<std::uint32_t>(bytes[i * 2 + 1]) << 8);
        if (cu == 0) continue;
        if (cu >= 0xD800 && cu <= 0xDBFF && i + 1 < units) {
            const std::uint32_t lo = static_cast<std::uint32_t>(bytes[(i + 1) * 2]) |
                                     (static_cast<std::uint32_t>(bytes[(i + 1) * 2 + 1]) << 8);
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                append(0x10000 + ((cu - 0xD800) << 10) + (lo - 0xDC00));
                ++i;
                continue;
            }
            append(0xFFFD);
            continue;
        }
        if (cu >= 0xDC00 && cu <= 0xDFFF) {
            append(0xFFFD);
            continue;
        }
        append(cu);
    }
    return out;
}

struct DownCellInfo {
    const TableCellContentValue* content = nullptr;
    bool block_cell = false;
    std::string text;
    std::uint32_t value_format_flags = 0;
    std::int32_t value_data_type = 0;
    std::uint32_t value_unit = 0;
    bool has_value = false;
    bool props_override = false;
    double own_text_height = 0.0;
};

DownCellInfo DownCellOf(const TableCellThickValue& cell, std::string* why) {
    DownCellInfo info;
    for (const auto& cc : cell.contents) {
        if (cc.content_type == 1) {
            if (info.content != nullptr) {
                *why = "格含多枚内容（未建模）";
                return info;
            }
            info.content = &cc;
        } else if (cc.content_type != 0) {
            info.block_cell = true;
        }
    }
    if (info.block_cell) {
        *why = "块格未建模";
        return info;
    }
    if (info.content != nullptr) {
        const TableCadValue& v = info.content->value;
        info.has_value = true;
        info.value_format_flags = v.format_flags;
        info.value_data_type = v.data_type;
        info.value_unit = v.unit;
        if (v.data_type == 4 || v.data_type == 0x200) {
            info.text = Utf16LeToUtf8(v.bytes);
        } else if (v.data_type == 1 && v.long_value != 0) {
            info.text = std::to_string(v.long_value);
        } else if (v.data_type == 2) {
            info.text = std::to_string(v.double_value);
        }
        if (info.content->content_format_flag != 0) {
            info.props_override = info.content->content_format.property_override_flags != 0;
            info.own_text_height = info.content->content_format.text_height;
        }
    }
    return info;
}

}

bool ConvertTableThickToThin(const TableGeometryValue& src, DwgVersion dst,
                             TableGeometryValue* out, std::string* why) {
    if (why != nullptr) why->clear();
    if (out == nullptr) return false;
    if (!src.thick_form || IsR2010Plus(dst)) {
        if (why != nullptr) *why = "非厚→薄方向";
        return false;
    }
    if (src.has_attribs) {
        if (why != nullptr) *why = "表带属性（num_owned>0）未建模";
        return false;
    }

    dwg::core::Diagnostics diags;
    if (!ProjectThickToThin(src, dst, out, &diags)) {
        if (why != nullptr) {
            *why = diags.ToText();
            if (why->empty()) *why = "厚→薄投影被拒";
        }
        return false;
    }
    return true;
}

bool WriteTableDownHandleStream(std::span<const std::uint8_t> data, std::size_t ms_start,
                                const EntityCommonSection& sec, DwgVersion src, DwgVersion dst,
                                std::int16_t type_code, std::int32_t cols, std::int32_t rows,
                                io::BitWriter& w, std::string* why) {
    if (why != nullptr) why->clear();
    EntityHandleStream captured;
    std::string hs_why;
    if (!TryParseEntityHandleStream(data, ms_start, sec, src, &captured, &hs_why)) {
        if (why != nullptr) *why = "源句柄流解析失败：" + hs_why;
        return false;
    }

    if (captured.type_axis.size() < 2) {
        if (why != nullptr)
            *why = "源类型轴槽数不足（n=" + std::to_string(captured.type_axis.size()) + "）";
        return false;
    }
    std::vector<io::HandleReference> thin_axis;
    thin_axis.push_back(captured.type_axis.front());
    thin_axis.push_back(captured.type_axis.back());
    const std::int64_t cell_slots = static_cast<std::int64_t>(cols) * rows;
    for (std::int64_t i = 0; i < cell_slots; ++i) thin_axis.push_back(io::HandleReference{5, 0});
    captured.type_axis = std::move(thin_axis);
    if (!TryWriteEntityHandleStream(w, captured, sec.common, src, type_code,
                                    format::TargetShape::ForVersion(dst), &hs_why)) {
        if (why != nullptr) *why = "目标句柄流写出失败：" + hs_why;
        return false;
    }
    return true;
}

}
