#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/io/byte_reader.hpp"
#include "dwg/core/objects/table_geometry_codec.hpp"

namespace dwg::core::objects {
namespace {

constexpr std::int16_t kThinTableFlag = 54;

constexpr std::uint32_t kTblTitleSuppressed = 0x00001;
constexpr std::uint32_t kTblReserved2 = 0x00002;
constexpr std::uint32_t kTblHorzMargin = 0x00008;
constexpr std::uint32_t kTblVertMargin = 0x00010;
constexpr std::uint32_t kTblDataHeight = 0x400000;

constexpr std::uint32_t kCellAlign = 0x00001;
constexpr std::uint32_t kCellBgFillNone = 0x00002;
constexpr std::uint32_t kCellBgColor = 0x00004;
constexpr std::uint32_t kCellTextHeight = 0x00020;

constexpr std::uint32_t kThickStyleAlignSet = 0x10;
constexpr std::uint32_t kThickStyleBgSet = 0x200;

std::string DecodeUtf16Le(const std::vector<std::uint8_t>& bytes) {
    if (bytes.empty()) return {};
    io::ByteReader br(bytes);
    return br.ReadUnicodeString();
}

bool DisplayTextOf(const TableCadValue& v, std::string* out, std::string* why) {
    if (!v.value_302.empty()) {
        *out = v.value_302;
        return true;
    }
    switch (v.data_type) {
        case 0:
            *out = v.value_300;
            return true;
        case 4:
        case 512:
            *out = DecodeUtf16Le(v.bytes);
            return true;
        case 1:
            *out = std::to_string(v.long_value);
            return true;
        case 2:
            *out = std::to_string(v.double_value);
            return true;
        default:
            *why = "值类型 dt=" + std::to_string(v.data_type) + " 无薄形显示串映射";
            return false;
    }
}

bool OnlyRoundtripChecksums(const std::vector<TableCustomItemValue>& items) {
    for (const auto& item : items) {
        if (item.name != "ACAD_ROUNDTRIP_2008_CELL_CHECKSUM") return false;
    }
    return true;
}

bool Refuse(Diagnostics* diags, const char* why) {
    if (diags != nullptr) {
        diags->Warn(std::string("TABLE 厚→薄投影被拒：") + why);
    }
    return false;
}

}

bool ProjectThickToThin(const TableGeometryValue& src, DwgVersion dst_version,
                        TableGeometryValue* out, Diagnostics* diags) {
    if (out == nullptr || !src.thick_form) return false;
    if (!IsR2010Plus(dst_version)) {

    } else {
        return false;
    }
    const TableThickBody& t = src.thick;
    if (t.columns.empty() || t.rows.empty()) return Refuse(diags, "空表（无列或无行）");
    if (t.has_break_data != 0) return Refuse(diags, "表断行数据未建模");
    if (t.num_field_refs != 0) return Refuse(diags, "字段引用未建模");
    for (const auto& c : t.columns) {
        if (!OnlyRoundtripChecksums(c.custom_items)) return Refuse(diags, "列自定义数据未建模");
    }
    for (const auto& r : t.rows) {
        if (!OnlyRoundtripChecksums(r.custom_items)) return Refuse(diags, "行自定义数据未建模");
    }

    TableGeometryValue g;
    g.thick_form = false;
    g.r2007_plus = IsR2007Plus(dst_version);
    g.r2013_plus = false;
    g.has_string_region = g.r2007_plus;

    g.ins_x = src.ins_x;
    g.ins_y = src.ins_y;
    g.ins_z = src.ins_z;
    g.scale_flag = src.scale_flag;
    g.scale_x = src.scale_x;
    g.scale_y = src.scale_y;
    g.scale_z = src.scale_z;
    g.rotation = src.rotation;
    g.rotation_is_zero = src.rotation == 0.0;
    g.normal_x = src.normal_x;
    g.normal_y = src.normal_y;
    g.normal_z = src.normal_z;
    g.normal_default_flag = false;
    g.has_attribs = src.has_attribs;

    TableThinBody& th = g.thin;
    th.table_flag = kThinTableFlag;
    th.horiz_x = t.horiz_x;
    th.horiz_y = t.horiz_y;
    th.horiz_z = t.horiz_z;
    const std::size_t cols = t.columns.size();
    const std::size_t rows = t.rows.size();
    th.cols = static_cast<std::int32_t>(cols);
    th.rows = static_cast<std::int32_t>(rows);
    th.col_widths.reserve(cols);
    for (const auto& c : t.columns) th.col_widths.push_back(c.width);
    th.row_heights.reserve(rows);
    double data_height = 0.0;
    for (const auto& r : t.rows) {
        th.row_heights.push_back(r.height);
        data_height = std::max(data_height, r.style.content_format.text_height);
    }

    struct MergeInfo {
        bool covered = false;
        std::uint32_t w = 1;
        std::uint32_t h = 1;
    };
    std::vector<std::vector<MergeInfo>> merged(rows, std::vector<MergeInfo>(cols));
    for (const auto& m : t.merged) {
        if (m.bottom >= rows || m.right >= cols || m.top > m.bottom || m.left > m.right) {
            return Refuse(diags, "合并矩形越界");
        }
        const std::uint32_t w = m.right - m.left + 1;
        const std::uint32_t h = m.bottom - m.top + 1;
        for (std::uint32_t ri = m.top; ri <= m.bottom; ++ri) {
            for (std::uint32_t ci = m.left; ci <= m.right; ++ci) {
                MergeInfo& mi = merged[ri][ci];
                const bool is_top_left = ri == m.top && ci == m.left;
                mi.covered = !is_top_left;
                mi.w = is_top_left ? w : 1;
                mi.h = is_top_left ? h : 1;
            }
        }
    }

    th.cells.reserve(rows * cols);
    for (std::size_t ri = 0; ri < rows; ++ri) {
        const auto& row = t.rows[ri];
        if (row.cells.size() != cols) return Refuse(diags, "行格数与列数不等");
        for (std::size_t ci = 0; ci < cols; ++ci) {
            const TableCellThickValue& sc = row.cells[ci];
            if (sc.state_flags != 0) return Refuse(diags, "格状态位非零未建模");
            if (!sc.tooltip.empty()) return Refuse(diags, "格提示串未建模");
            if (!OnlyRoundtripChecksums(sc.custom_items)) {
                return Refuse(diags, "格自定义数据未建模");
            }
            if (sc.link_flag != 0) return Refuse(diags, "格链接未建模");
            if (sc.contents.size() > 1) return Refuse(diags, "多内容格未建模");

            TableCellThinValue c;
            const MergeInfo& mi = merged[ri][ci];
            c.is_merged = mi.covered;
            c.merged_width = mi.w;
            c.merged_height = mi.h;
            c.edge_flags = 0;
            c.is_autofit = false;

            std::string why;
            if (mi.covered) {

                c.type = 1;
                if (!g.r2007_plus) {
                    c.text.clear();
                    c.text_trailing_nul = true;
                } else {
                    c.value = TableCadValue{};
                    c.value.format_flags = 0x3;
                    c.value.data_type = 0;
                }
                c.has_override = true;
                c.override_flags |= kCellTextHeight;
                c.text_height = row.style.content_format.text_height;
            } else if (sc.contents.empty()) {
                c.type = 0;
            } else {
                const TableCellContentValue& cc = sc.contents.front();
                if (cc.content_type != 1) {
                    return Refuse(diags, cc.content_type == 4 ? "块格未建模"
                                                              : "未知内容类型未建模");
                }
                if (!cc.attrs.empty()) return Refuse(diags, "格属性引用未建模");
                c.type = 1;
                c.rotation = cc.content_format.rotation;
                if (!g.r2007_plus) {
                    if (!DisplayTextOf(cc.value, &c.text, &why)) return Refuse(diags, why.c_str());
                    c.text_trailing_nul = true;
                } else {
                    const TableCadValue& v = cc.value;
                    if (v.data_type != 0 && v.data_type != 1 && v.data_type != 2 &&
                        v.data_type != 4 && v.data_type != 8 && v.data_type != 16 &&
                        v.data_type != 32 && v.data_type != 512) {
                        return Refuse(diags, "值类型无薄形值联合映射");
                    }
                    if (v.bytes.size() > 0x7FFF) return Refuse(diags, "值字节数超薄形 BS 上限");
                    c.value = v;

                    if ((c.value.format_flags & 0x2) != 0) c.value.format_flags |= 0x4;
                }

                c.has_override = true;
                c.override_flags |= kCellTextHeight;
                c.text_height = cc.content_format.text_height;
            }
            const TableCellStyleValue& st = sc.cell_style;
            if ((st.property_override_flags & kThickStyleAlignSet) != 0) {
                c.override_flags |= kCellAlign;
                c.alignment = static_cast<std::int16_t>(st.content_format.alignment);
            }
            if ((st.property_override_flags & kThickStyleBgSet) != 0) {
                c.override_flags |= kCellBgFillNone | kCellBgColor;
                c.bg_fill_none = false;
                c.bg_color = st.background_color;
            }
            th.cells.push_back(std::move(c));
        }
    }

    const TableCellStyleValue& base = t.base_style;
    const bool has_margins = base.margin_flags != 0;
    th.has_override = true;
    th.override_flags = kTblTitleSuppressed | kTblReserved2 | kTblHorzMargin | kTblVertMargin |
                        kTblDataHeight;
    th.title_suppressed = true;
    th.horz_margin = has_margins ? base.margins[0] : 0.0;
    th.vert_margin = has_margins ? base.margins[1] : 0.0;

    th.data_align = 0;
    th.data_h = data_height;

    for (auto& bg : th.border_groups) bg.present = false;

    *out = std::move(g);
    return true;
}

}
