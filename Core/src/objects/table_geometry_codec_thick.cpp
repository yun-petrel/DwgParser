#include <cstdio>
#include <cstdlib>
#include <utility>

#include "dwg/core/objects/table_geometry_codec.hpp"
#include "table_geometry_codec_detail.hpp"

namespace dwg::core::objects {
namespace table_detail {

void ParseCellContent(io::BitReader& br, TableCellContentValue* cc) {
    cc->content_type = br.ReadBL();
    if (cc->content_type == 1) ParseCadValue(br, true, &cc->value);

    const std::int32_t num_attrs = br.ReadBL();
    if (num_attrs < 0 || num_attrs > 5000) throw io::BitStreamError("TABLE 格属性枚越界");
    cc->attrs.reserve(static_cast<std::size_t>(num_attrs));
    for (std::int32_t i = 0; i < num_attrs; ++i) {
        TableCellContentValue::Attr a;
        a.value = br.ReadTV();
        a.value_trailing_nul = br.LastTvTrailingNul();
        a.index = br.ReadBL();
        cc->attrs.push_back(std::move(a));
    }
    cc->content_format_flag = br.ReadBS();
    if (cc->content_format_flag != 0) ParseContentFormat(br, &cc->content_format);
}

void WriteCellContent(WriteCtx& ctx, const TableCellContentValue& cc) {
    io::BitWriter& w = *ctx.w;
    w.WriteBL(static_cast<std::uint32_t>(cc.content_type));
    if (cc.content_type == 1) WriteCadValue(ctx, true, cc.value);
    w.WriteBL(static_cast<std::uint32_t>(cc.attrs.size()));
    for (const auto& a : cc.attrs) {
        ctx.Tv(a.value, a.value_trailing_nul);
        w.WriteBL(a.index);
    }
    w.WriteBS(cc.content_format_flag);
    if (cc.content_format_flag != 0) WriteContentFormat(ctx, cc.content_format);
}

void ParseCellThick(io::BitReader& br, TableCellThickValue* c) {
    const bool ctrace = std::getenv("DWG_T1090_TABLE_TRACE") != nullptr;
    auto tp = [&](const char* name) {
        if (ctrace) std::fprintf(stderr, "CTRACE %-20s @%lld\n", name,
                                 static_cast<long long>(br.BitPosition()));
    };
    tp("state_flags"); c->state_flags = br.ReadBL();
    tp("tooltip"); c->tooltip = br.ReadTV();
    c->tooltip_trailing_nul = br.LastTvTrailingNul();
    tp("custom_data"); c->custom_data = br.ReadBL();
    tp("nd"); std::int32_t nd = br.ReadBL();
    ParseCustomItems(br, nd, &c->custom_items);
    tp("link_flag"); c->link_flag = br.ReadBL();
    if (c->link_flag != 0) {
        c->link_rows = br.ReadBL();
        c->link_cols = br.ReadBL();
        c->link_unknown = br.ReadBL();
    }
    tp("ncc"); const std::int32_t ncc = br.ReadBL();
    if (ncc < 0 || ncc > 5000) throw io::BitStreamError("TABLE 格内容枚越界");
    c->contents.reserve(static_cast<std::size_t>(ncc));
    for (std::int32_t i = 0; i < ncc; ++i) {
        TableCellContentValue cc;
        tp("content"); ParseCellContent(br, &cc);
        c->contents.push_back(std::move(cc));
    }
    tp("cell_style"); ParseCellStyle(br, &c->cell_style);
    tp("style_id"); c->style_id = br.ReadBL();
    tp("geom_flag"); c->geom_flag = br.ReadBL();
    if (c->geom_flag != 0) {
        tp("geom_data_flag"); c->geom_data_flag = br.ReadBL();
        tp("geom_w"); c->geom_width_w_gap = br.ReadBD();
        tp("geom_h"); c->geom_height_w_gap = br.ReadBD();
        tp("ng"); const std::int32_t ng = br.ReadBL();
        if (ng < 0 || ng > 5000) throw io::BitStreamError("TABLE 几何枚越界");
        c->geom_items.reserve(static_cast<std::size_t>(ng));
        for (std::int32_t i = 0; i < ng; ++i) {
            TableCellThickValue::GeomItem gi;
            tp("geom_item");
            br.Read3BD(gi.dtl_x, gi.dtl_y, gi.dtl_z);
            br.Read3BD(gi.dc_x, gi.dc_y, gi.dc_z);
            gi.content_width = br.ReadBD();
            gi.content_height = br.ReadBD();
            gi.width = br.ReadBD();
            gi.height = br.ReadBD();
            gi.unknown = br.ReadBL();
            c->geom_items.push_back(std::move(gi));
        }
    }
}

void WriteCellThick(WriteCtx& ctx, const TableCellThickValue& c) {
    io::BitWriter& w = *ctx.w;
    const bool ctrace = std::getenv("DWG_T1090_TABLE_WTRACE") != nullptr;
    auto wp = [&](const char* name) {
        if (ctrace) std::fprintf(stderr, "CWRITE %-20s @%lld\n", name,
                                 static_cast<long long>(w.BitPosition()));
    };
    wp("state_flags"); w.WriteBL(c.state_flags);
    wp("tooltip"); ctx.Tv(c.tooltip, c.tooltip_trailing_nul);
    wp("custom_data"); w.WriteBL(c.custom_data);
    wp("nd"); w.WriteBL(static_cast<std::uint32_t>(c.custom_items.size()));
    WriteCustomItems(ctx, c.custom_items);
    wp("link_flag"); w.WriteBL(c.link_flag);
    if (c.link_flag != 0) {
        w.WriteBL(c.link_rows);
        w.WriteBL(c.link_cols);
        w.WriteBL(c.link_unknown);
    }
    wp("ncc"); w.WriteBL(static_cast<std::uint32_t>(c.contents.size()));
    for (const auto& cc : c.contents) {
        wp("content");
        WriteCellContent(ctx, cc);
    }
    wp("cell_style"); WriteCellStyle(ctx, c.cell_style);
    wp("style_id"); w.WriteBL(c.style_id);
    wp("geom_flag"); w.WriteBL(c.geom_flag);
    if (c.geom_flag != 0) {
        wp("geom_data_flag"); w.WriteBL(c.geom_data_flag);
        wp("geom_w"); w.WriteBD(c.geom_width_w_gap);
        w.WriteBD(c.geom_height_w_gap);
        w.WriteBL(static_cast<std::uint32_t>(c.geom_items.size()));
        for (const auto& gi : c.geom_items) {
            w.Write3BD(gi.dtl_x, gi.dtl_y, gi.dtl_z);
            w.Write3BD(gi.dc_x, gi.dc_y, gi.dc_z);
            w.WriteBD(gi.content_width);
            w.WriteBD(gi.content_height);
            w.WriteBD(gi.width);
            w.WriteBD(gi.height);
            w.WriteBL(gi.unknown);
        }
    }
}

bool ParseThickTable(io::BitReader& br, TableGeometryValue* out) {
    const bool r2013_plus = out->r2013_plus;
    const bool trace = std::getenv("DWG_T1090_TABLE_TRACE") != nullptr;
    auto tp = [&](const char* name) {
        if (trace) std::fprintf(stderr, "TRACE %-22s @%lld\n", name,
                                static_cast<long long>(br.BitPosition()));
    };
    ParseInsertPrefix(br, true, out);
    TableThickBody& t = out->thick;

    tp("unknown_rc"); t.unknown_rc = br.ReadRC();
    tp("unknown_bl"); t.unknown_bl = br.ReadBL();
    tp("head_slot"); t.head_slot = r2013_plus ? br.ReadBL() : (br.ReadB() ? 1 : 0);
    tp("table_name"); t.table_name = br.ReadTV();
    t.table_name_trailing_nul = br.LastTvTrailingNul();
    tp("description"); t.description = br.ReadTV();
    t.description_trailing_nul = br.LastTvTrailingNul();

    tp("num_cols"); const std::int32_t num_cols = br.ReadBL();
    if (num_cols < 0 || num_cols > 5000) throw io::BitStreamError("TABLE 列数越界");
    t.columns.reserve(static_cast<std::size_t>(num_cols));
    for (std::int32_t i = 0; i < num_cols; ++i) {
        TableThickBody::Column col;
        tp("col.name"); col.name = br.ReadTV();
        col.name_trailing_nul = br.LastTvTrailingNul();
        tp("col.custom_data"); col.custom_data = br.ReadBL();
        tp("col.nd"); const std::int32_t nd = br.ReadBL();
        ParseCustomItems(br, nd, &col.custom_items);
        tp("col.style"); ParseCellStyle(br, &col.style);
        tp("col.style_id"); col.style_id = br.ReadBL();
        tp("col.width"); col.width = br.ReadBD();
        t.columns.push_back(std::move(col));
    }

    tp("num_rows"); const std::int32_t num_rows = br.ReadBL();
    if (num_rows < 0 || num_rows > 5000) throw io::BitStreamError("TABLE 行数越界");
    std::int32_t total_cells = 0;
    t.rows.reserve(static_cast<std::size_t>(num_rows));
    for (std::int32_t i = 0; i < num_rows; ++i) {
        TableThickBody::Row row;
        tp("row.ncells"); const std::int32_t ncells = br.ReadBL();
        if (ncells < 0 || ncells > 5000 || total_cells + ncells > 250000)
            throw io::BitStreamError("TABLE 格数越界");
        total_cells += ncells;
        row.cells.reserve(static_cast<std::size_t>(ncells));
        for (std::int32_t j = 0; j < ncells; ++j) {
            TableCellThickValue c;
            tp("row.cell");
            ParseCellThick(br, &c);
            row.cells.push_back(std::move(c));
        }
        tp("row.custom_data"); row.custom_data = br.ReadBL();
        tp("row.nd"); const std::int32_t nd = br.ReadBL();
        ParseCustomItems(br, nd, &row.custom_items);
        tp("row.style"); ParseCellStyle(br, &row.style);
        tp("row.style_id"); row.style_id = br.ReadBL();
        tp("row.height"); row.height = br.ReadBD();
        t.rows.push_back(std::move(row));
    }

    tp("num_field_refs"); t.num_field_refs = br.ReadBL();
    if (static_cast<std::int32_t>(t.num_field_refs) < 0 ||
        static_cast<std::int32_t>(t.num_field_refs) > 5000)
        throw io::BitStreamError("TABLE 字段引用枚越界");
    tp("base_style"); ParseCellStyle(br, &t.base_style);
    tp("merged"); const std::int32_t num_merged = br.ReadBL();
    if (num_merged < 0 || num_merged > 250000) throw io::BitStreamError("TABLE 合并格枚越界");
    tp("tail");
    t.merged.reserve(static_cast<std::size_t>(num_merged));
    for (std::int32_t i = 0; i < num_merged; ++i) {
        TableThickBody::MergedRect m;
        m.top = br.ReadBL();
        m.left = br.ReadBL();
        m.bottom = br.ReadBL();
        m.right = br.ReadBL();
        t.merged.push_back(m);
    }

    t.tail_unknown_bs = br.ReadBS();
    br.Read3BD(t.horiz_x, t.horiz_y, t.horiz_z);
    t.has_break_data = br.ReadBL();
    if (t.has_break_data == 1) {
        t.break_flag = br.ReadBL();
        t.break_flow_direction = br.ReadBL();
        t.break_spacing = br.ReadBD();
        t.break_unknown1 = br.ReadBL();
        t.break_unknown2 = br.ReadBL();
        const std::int32_t nh = br.ReadBL();
        if (nh < 0 || nh > 5000) throw io::BitStreamError("TABLE 断高枚越界");
        t.break_heights.reserve(static_cast<std::size_t>(nh));
        for (std::int32_t i = 0; i < nh; ++i) {
            TableThickBody::BreakHeight bh;
            br.Read3BD(bh.px, bh.py, bh.pz);
            bh.height = br.ReadBD();
            bh.flag = br.ReadBL();
            t.break_heights.push_back(bh);
        }
    }
    const std::int32_t num_break_rows = br.ReadBL();
    if (num_break_rows < 0 || num_break_rows > 5000)
        throw io::BitStreamError("TABLE 断行枚越界");
    t.break_rows.reserve(static_cast<std::size_t>(num_break_rows));
    for (std::int32_t i = 0; i < num_break_rows; ++i) {
        TableThickBody::BreakRow brw;
        br.Read3BD(brw.px, brw.py, brw.pz);
        brw.start = br.ReadBL();
        brw.end = br.ReadBL();
        t.break_rows.push_back(brw);
    }

    const std::int64_t string_start = br.StringStreamStartBit();
    if (string_start > 0 && br.BitPosition() != string_start) return false;
    return true;
}

void WriteThickTable(WriteCtx& ctx, const TableGeometryValue& g, bool r2013_plus) {
    io::BitWriter& w = *ctx.w;
    const TableThickBody& t = g.thick;
    const bool wtrace = std::getenv("DWG_T1090_TABLE_WTRACE") != nullptr;
    auto wp = [&](const char* name) {
        if (wtrace) std::fprintf(stderr, "WTRACE %-22s @%lld\n", name,
                                 static_cast<long long>(w.BitPosition()));
    };

    WriteInsertPrefix(ctx, true, g);

    wp("unknown_rc"); w.WriteRC(t.unknown_rc);
    wp("unknown_bl"); w.WriteBL(t.unknown_bl);
    wp("head_slot");
    if (r2013_plus) {

        const std::uint32_t slot = g.r2013_plus ? static_cast<std::uint32_t>(t.head_slot) : 0u;
        w.WriteBL(slot);
    }
    else

        w.WriteB(true);
    wp("table_name"); ctx.Tv(t.table_name, t.table_name_trailing_nul);
    wp("description"); ctx.Tv(t.description, t.description_trailing_nul);

    wp("num_cols"); w.WriteBL(static_cast<std::uint32_t>(t.columns.size()));
    for (const auto& col : t.columns) {
        wp("col.name"); ctx.Tv(col.name, col.name_trailing_nul);
        wp("col.custom_data"); w.WriteBL(col.custom_data);
        wp("col.nd"); w.WriteBL(static_cast<std::uint32_t>(col.custom_items.size()));
        WriteCustomItems(ctx, col.custom_items);
        wp("col.style"); WriteCellStyle(ctx, col.style);
        wp("col.style_id"); w.WriteBL(col.style_id);
        wp("col.width"); w.WriteBD(col.width);
    }

    wp("num_rows"); w.WriteBL(static_cast<std::uint32_t>(t.rows.size()));
    for (const auto& row : t.rows) {
        wp("row.ncells"); w.WriteBL(static_cast<std::uint32_t>(row.cells.size()));
        for (const auto& c : row.cells) {
            wp("row.cell");
            WriteCellThick(ctx, c);
        }
        wp("row.custom_data"); w.WriteBL(row.custom_data);
        wp("row.nd"); w.WriteBL(static_cast<std::uint32_t>(row.custom_items.size()));
        WriteCustomItems(ctx, row.custom_items);
        wp("row.style"); WriteCellStyle(ctx, row.style);
        wp("row.style_id"); w.WriteBL(row.style_id);
        wp("row.height"); w.WriteBD(row.height);
    }

    wp("num_field_refs"); w.WriteBL(t.num_field_refs);
    wp("base_style"); WriteCellStyle(ctx, t.base_style);
    wp("merged"); w.WriteBL(static_cast<std::uint32_t>(t.merged.size()));
    for (const auto& m : t.merged) {
        w.WriteBL(m.top);
        w.WriteBL(m.left);
        w.WriteBL(m.bottom);
        w.WriteBL(m.right);
    }

    w.WriteBS(t.tail_unknown_bs);
    w.Write3BD(t.horiz_x, t.horiz_y, t.horiz_z);
    w.WriteBL(static_cast<std::uint32_t>(t.has_break_data));
    if (t.has_break_data == 1) {
        w.WriteBL(t.break_flag);
        w.WriteBL(t.break_flow_direction);
        w.WriteBD(t.break_spacing);
        w.WriteBL(t.break_unknown1);
        w.WriteBL(t.break_unknown2);
        w.WriteBL(static_cast<std::uint32_t>(t.break_heights.size()));
        for (const auto& bh : t.break_heights) {
            w.Write3BD(bh.px, bh.py, bh.pz);
            w.WriteBD(bh.height);
            w.WriteBL(bh.flag);
        }
    }
    w.WriteBL(static_cast<std::uint32_t>(t.break_rows.size()));
    for (const auto& brw : t.break_rows) {
        w.Write3BD(brw.px, brw.py, brw.pz);
        w.WriteBL(brw.start);
        w.WriteBL(brw.end);
    }
}

}
}
