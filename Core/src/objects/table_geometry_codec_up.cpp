#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/objects/handle_stream_writer.hpp"
#include "dwg/core/objects/table_geometry_codec.hpp"
#include "table_geometry_codec_detail.hpp"

namespace dwg::core::objects {
namespace {

constexpr std::int16_t kCsTypeCol = 3, kCsTypeRow = 2, kCsTypeCell = 1, kCsTypeBase = 4;
constexpr std::int16_t kCsDataFlags = 1;
constexpr std::uint32_t kCsBgRgb = 0xC8000000u;
constexpr std::uint32_t kCfColorRgb = 0xC1000000u;
constexpr std::uint32_t kColCsPovr = 128, kRowCsPovr = 15488, kBaseCsPovr = 408576;
constexpr std::uint32_t kCellCsPovrPlain = 408576, kCellCsPovrAligned = 408592;
constexpr std::uint32_t kCfPovrPlain = 128, kCfPovrAligned = 192;
constexpr std::int32_t kVdtGeneral = 512, kVdtString = 4;
constexpr double kColCsTextHeight = 0.09857894893196777;
constexpr double kCellCsTextHeight = 0.18;
constexpr std::int16_t kTailUnknownBs = 38;
constexpr std::uint32_t kCfAlignRow = 1, kCfAlignCell = 5;

TableCmcValue Cmc(std::uint32_t rgb) {
    TableCmcValue c;
    c.index = 0;
    c.rgb = rgb;
    c.flag = 0;
    return c;
}

TableContentFormatValue ContentFormat(std::uint32_t povr, std::int32_t vdt,
                                      std::uint32_t align, double text_height) {
    TableContentFormatValue f;
    f.property_override_flags = povr;
    f.property_flags = 0;
    f.value_data_type = vdt;
    f.value_unit_type = 0;
    f.rotation = 0.0;
    f.scale = 1.0;
    f.alignment = align;
    f.content_color = Cmc(kCfColorRgb);
    f.text_height = text_height;
    return f;
}

TableCellStyleValue StyleShort(std::int16_t type) {
    TableCellStyleValue s;
    s.type = type;
    s.data_flags = 0;
    return s;
}

TableCellStyleValue StyleFull(std::int16_t type, std::uint32_t povr, std::uint32_t align,
                              double text_height, bool margins_on, double hmargin,
                              double vmargin) {
    TableCellStyleValue s;
    s.type = type;
    s.data_flags = kCsDataFlags;
    s.property_override_flags = povr;
    s.merge_flags = 0;
    s.background_color = Cmc(kCsBgRgb);
    s.content_layout = 1;
    s.content_format = ContentFormat(0, kVdtGeneral, align, text_height);
    s.margin_flags = margins_on ? 1 : 0;
    if (margins_on) {
        s.margins = {hmargin, hmargin, hmargin, hmargin, vmargin, vmargin};
    }
    return s;
}

TableCadValue CellValueFromThin(const TableCellThinValue& c) {
    TableCadValue v;
    v.format_flags = 0;
    std::string text = c.value.value_300.empty() ? c.text : c.value.value_300;
    if (!text.empty()) {
        v.data_type = kVdtString;
        v.bytes.reserve(text.size() * 2 + 2);
        for (unsigned char ch : text) {
            v.bytes.push_back(static_cast<std::uint8_t>(ch));
            v.bytes.push_back(0);
        }
        v.bytes.push_back(0);
        v.bytes.push_back(0);
    } else {

        v.data_type = 0;
    }
    v.unit = 0;
    return v;
}

TableCellThickValue CellFromThin(const TableCellThinValue* c, bool has_content,
                                 double row_text_height) {
    TableCellThickValue out;
    out.state_flags = 0;
    out.custom_data = 0;
    out.link_flag = 0;
    out.cell_style = StyleFull(kCsTypeCell, kCellCsPovrPlain, kCfAlignCell,
                               kCellCsTextHeight, false, 0.0, 0.0);
    out.style_id = 0;
    out.geom_flag = 0;
    if (has_content && c != nullptr) {
        TableCellContentValue cc;
        cc.content_type = 1;
        cc.value = CellValueFromThin(*c);
        cc.content_format_flag = 1;
        cc.content_format = ContentFormat(kCfPovrPlain, kVdtString, kCfAlignRow,
                                          row_text_height > 0 ? row_text_height
                                                              : kCellCsTextHeight);
        out.contents.push_back(std::move(cc));
    }
    return out;
}

}

bool ConvertTableThinToThick(const TableGeometryValue& src, DwgVersion dst,
                             TableGeometryValue* out, std::string* why) {
    if (why != nullptr) why->clear();
    if (out == nullptr) {
        if (why != nullptr) *why = "out 为空";
        return false;
    }
    if (src.thick_form || !IsR2010Plus(dst)) {
        if (why != nullptr) *why = "非薄→厚方向";
        return false;
    }
    const TableThinBody& s = src.thin;
    if (s.cols <= 0 || s.rows <= 0 || s.cols > 5000 || s.rows > 5000) {
        if (why != nullptr) *why = "薄形列行数越界";
        return false;
    }
    const std::int64_t cell_count = static_cast<std::int64_t>(s.cols) * s.rows;
    if (cell_count > 250000) {
        if (why != nullptr) *why = "薄形格总数越界";
        return false;
    }

    *out = src;
    out->thick_form = true;
    out->r2007_plus = true;
    out->r2013_plus = static_cast<std::uint16_t>(dst) >=
                      static_cast<std::uint16_t>(DwgVersion::kAc1027);
    out->has_string_region = true;
    TableThickBody& t = out->thick;

    t.unknown_rc = 0;
    t.unknown_bl = 0;
    t.head_slot = 0;
    t.table_name.clear();
    t.description.clear();
    t.num_field_refs = 0;
    t.tail_unknown_bs = kTailUnknownBs;
    t.horiz_x = s.horiz_x;
    t.horiz_y = s.horiz_y;
    t.horiz_z = s.horiz_z;
    t.has_break_data = 0;

    t.columns.clear();
    t.columns.reserve(static_cast<std::size_t>(s.cols));
    for (std::int32_t i = 0; i < s.cols; ++i) {
        TableThickBody::Column col;
        col.custom_data = 0;
        col.style = StyleShort(kCsTypeCol);
        col.style_id = 0;
        col.width = i < static_cast<std::int32_t>(s.col_widths.size()) ? s.col_widths[i] : 0.0;
        t.columns.push_back(std::move(col));
    }

    t.rows.clear();
    t.rows.reserve(static_cast<std::size_t>(s.rows));
    const double data_h = s.data_h > 0 ? s.data_h : kCellCsTextHeight;
    for (std::int32_t r = 0; r < s.rows; ++r) {
        TableThickBody::Row row;
        row.cells.reserve(static_cast<std::size_t>(s.cols));
        for (std::int32_t c = 0; c < s.cols; ++c) {
            const std::int64_t idx = static_cast<std::int64_t>(r) * s.cols + c;
            const TableCellThinValue* tc = idx < static_cast<std::int64_t>(s.cells.size())
                                               ? &s.cells[static_cast<std::size_t>(idx)]
                                               : nullptr;
            const bool has_content =
                tc != nullptr &&
                (tc->type == 1 || !tc->text.empty() || !tc->value.value_300.empty());
            row.cells.push_back(CellFromThin(tc, has_content, data_h));
        }
        row.custom_data = 0;
        row.style = StyleShort(kCsTypeRow);
        row.style_id = 3;
        row.height = r < static_cast<std::int32_t>(s.row_heights.size()) ? s.row_heights[r] : 0.0;
        t.rows.push_back(std::move(row));
    }

    t.base_style = StyleFull(kCsTypeBase, 0, kCfAlignRow, kCellCsTextHeight, false, 0.0, 0.0);

    t.merged.clear();
    for (std::int32_t r = 0; r < s.rows; ++r) {
        for (std::int32_t c = 0; c < s.cols; ++c) {
            const std::int64_t idx = static_cast<std::int64_t>(r) * s.cols + c;
            if (idx >= static_cast<std::int64_t>(s.cells.size())) break;
            const TableCellThinValue& cell = s.cells[static_cast<std::size_t>(idx)];
            if (cell.is_merged) continue;
            const std::int32_t span_c = cell.merged_width > 1 ? cell.merged_width : 1;
            const std::int32_t span_r = cell.merged_height > 1 ? cell.merged_height : 1;
            if (span_c == 1 && span_r == 1) continue;
            if (r + span_r > s.rows || c + span_c > s.cols) continue;
            TableThickBody::MergedRect m;
            m.top = static_cast<std::uint32_t>(r);
            m.left = static_cast<std::uint32_t>(c);
            m.bottom = static_cast<std::uint32_t>(r + span_r - 1);
            m.right = static_cast<std::uint32_t>(c + span_c - 1);
            t.merged.push_back(m);
        }
    }

    t.break_rows.clear();
    {
        TableThickBody::BreakRow brw;
        brw.px = brw.py = brw.pz = 0.0;
        brw.start = 0;
        brw.end = static_cast<std::uint32_t>(s.rows - 1);
        t.break_rows.push_back(brw);
    }
    return true;
}

bool WriteTableUpHandleStream(std::span<const std::uint8_t> data, std::size_t ms_start,
                              const EntityCommonSection& sec, DwgVersion src, DwgVersion dst,
                              std::int16_t type_code, std::int32_t cols, std::int32_t rows,
                              const std::vector<bool>& cell_has_content,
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
    const io::HandleReference block_header = captured.type_axis.front();
    const io::HandleReference table_style = captured.type_axis[1];

    const io::HandleReference empty{5, 0};
    std::vector<io::HandleReference> up_axis;
    up_axis.push_back(block_header);
    up_axis.push_back(io::HandleReference{4, 0});
    up_axis.push_back(empty);
    for (std::int32_t r = 0; r < rows; ++r) {
        for (std::int32_t c = 0; c < cols; ++c) {
            const std::int64_t idx = static_cast<std::int64_t>(r) * cols + c;
            const bool has_content = idx < static_cast<std::int64_t>(cell_has_content.size()) &&
                                     cell_has_content[static_cast<std::size_t>(idx)];
            if (has_content) up_axis.push_back(empty);
            up_axis.push_back(empty);
        }
    }
    up_axis.push_back(empty);
    up_axis.push_back(table_style);
    captured.type_axis = std::move(up_axis);

    if (!TryWriteEntityHandleStream(w, captured, sec.common, src, type_code,
                                    format::TargetShape::ForVersion(dst), &hs_why,
                                    true)) {
        if (why != nullptr) *why = "目标句柄流写出失败：" + hs_why;
        return false;
    }
    return true;
}

}
