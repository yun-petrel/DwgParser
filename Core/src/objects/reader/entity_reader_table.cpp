#include "dwg/core/objects/reader/entity_reader.hpp"

#include <cmath>
#include <cstring>

#include "entity_reader_families.hpp"
#include "dwg/core/model/entities/table.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects::families {

namespace {

TableCmcColorCapture ReadCmcColor(io::BitReader& br) {
    TableCmcColorCapture c;
    c.present = true;
    c.index = br.ReadBS();
    c.rgb = static_cast<std::uint32_t>(br.ReadBL());
    const std::uint8_t flag = static_cast<std::uint8_t>(br.ReadRC());
    if (flag < 4) {
        if ((flag & 1) != 0) c.name = br.ReadTV();
        if ((flag & 2) != 0) c.book_name = br.ReadTV();
    }
    return c;
}

void SkipCmc(io::BitReader& br) { (void)ReadCmcColor(br); }

}

std::int64_t SkipContentFormatThin(io::BitReader& br, CellStyleShape* shape) {
    const std::int64_t property_override_flags = br.ReadBL();
    (void)br.ReadBL();
    (void)br.ReadBL();
    (void)br.ReadBL();
    (void)br.ReadTV();
    (void)br.ReadBD();
    (void)br.ReadBD();
    const std::int64_t alignment = br.ReadBL();
    SkipCmc(br);
    const double text_height = br.ReadBD();
    if (shape != nullptr) {
        shape->has_content_format = true;
        shape->content_alignment = alignment;
        shape->content_text_height = text_height;
    }
    return property_override_flags;
}

void SkipCellStyle(io::BitReader& br, CellStyleShape* shape = nullptr) {
    (void)br.ReadBL();
    const std::int16_t data_flags = br.ReadBS();
    if (shape != nullptr) shape->data_flags = data_flags;
    if (data_flags == 0) return;
    (void)br.ReadBL();
    (void)br.ReadBL();
    SkipCmc(br);
    (void)br.ReadBL();
    SkipContentFormatThin(br, shape);
    const std::int16_t margin_flags = br.ReadBS();
    if (margin_flags != 0) {
        if (shape != nullptr) {
            shape->margin_override_flags = margin_flags;
            shape->margins.assign(6, 0.0);
        }
        for (int i = 0; i < 6; ++i) {
            const double m = br.ReadBD();
            if (shape != nullptr) shape->margins[static_cast<std::size_t>(i)] = m;
        }
    }
    const std::int32_t num_borders = br.ReadBL();
    if (num_borders < 0 || num_borders > 5000) throw io::BitStreamError("TABLE 边框枚越界");
    for (std::int32_t i = 0; i < num_borders; ++i) {
        const std::int32_t edge = br.ReadBL();
        if (edge == 0) continue;
        if (edge != 1 && edge != 2 && edge != 4 && edge != 8 && edge != 0x10 && edge != 0x20)
            continue;
        if (shape != nullptr) ++shape->borders;
        (void)br.ReadBL();
        (void)br.ReadBL();
        SkipCmc(br);
        (void)br.ReadBL();
        (void)br.ReadBL();
        (void)br.ReadBD();
    }
}

int ReadCadValue(io::BitReader& br, bool r2007_plus, TableCell* cell) {
    int format_flags = 0;
    if (r2007_plus) format_flags = br.ReadBL();
    const std::int32_t data_type = br.ReadBL();
    int hs_refs = 0;
    switch (data_type) {
        case 0:

            if (format_flags == 6 || !r2007_plus) (void)br.ReadBL();
            break;
        case 1: {
            const std::int32_t v = br.ReadBL();
            if (cell) cell->long_placeholder = v;
            break;
        }
        case 2: {
            const double d = br.ReadBD();
            if (cell) cell->double_placeholder = d;
            break;
        }
        case 4:
        case 0x200: {

            const std::int32_t len = br.ReadBL();
            if (len < 0 || len > 0x200000) throw io::BitStreamError("TABLE 格正文长度越界");
            std::vector<std::uint8_t> bytes(static_cast<std::size_t>(len));
            for (auto& b : bytes) b = br.ReadRC();
            if (cell) {
                if (r2007_plus && len >= 2) {

                    std::u16string u16;
                    for (std::int32_t i = 0; i + 1 < len; i += 2)
                        u16.push_back(static_cast<char16_t>(bytes[i] | (bytes[i + 1] << 8)));
                    if (!u16.empty() && u16.back() == u'\0') u16.pop_back();
                    cell->text.clear();
                    for (char16_t ch : u16) {
                        if (ch >= 0xD800 && ch <= 0xDBFF) continue;
                        if (ch >= 0xDC00 && ch <= 0xDFFF) continue;
                        if (ch < 0x80) {
                            cell->text.push_back(static_cast<char>(ch));
                        } else if (ch < 0x800) {
                            cell->text.push_back(static_cast<char>(0xC0 | (ch >> 6)));
                            cell->text.push_back(static_cast<char>(0x80 | (ch & 0x3F)));
                        } else {
                            cell->text.push_back(static_cast<char>(0xE0 | (ch >> 12)));
                            cell->text.push_back(static_cast<char>(0x80 | ((ch >> 6) & 0x3F)));
                            cell->text.push_back(static_cast<char>(0x80 | (ch & 0x3F)));
                        }
                    }
                } else if (!r2007_plus) {
                    if (!bytes.empty() && bytes.back() == 0) bytes.pop_back();
                    cell->text.assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
                }
            }
            break;
        }
        case 8: {
            const std::int32_t sz = br.ReadBL();
            if (sz < 0 || sz > 0x10000) throw io::BitStreamError("TABLE 日期值长度越界");
            for (std::int32_t i = 0; i < sz; ++i) (void)br.ReadRC();
            break;
        }
        case 16: {

            if (br.ReadBL() > 0) { (void)br.ReadRD(); (void)br.ReadRD(); }
            break;
        }
        case 32: {
            if (br.ReadBL() > 0) { (void)br.ReadRD(); (void)br.ReadRD(); (void)br.ReadRD(); }
            break;
        }
        case 64: hs_refs = 1; break;
        default: break;
    }
    if (cell) {
        cell->value_data_type = data_type;
        cell->value_format_flags = format_flags;
    }
    if (r2007_plus) {
        const std::int32_t unit = br.ReadBL();
        if (cell) cell->value_unit_type = unit;
        (void)br.ReadTV();
        if (unit != 12) {
            const std::string vs = br.ReadTV();
            if (cell) cell->formatted_value = vs;
        }
    }
    return hs_refs;
}

void SkipCustomDataItem(io::BitReader& br, bool r2007_plus) {
    (void)br.ReadTV();
    (void)ReadCadValue(br, r2007_plus, nullptr);
}

void ReadCellContent(io::BitReader& br, TableCell& cell, bool primary, CellShape* shape) {
    const std::int32_t content_type = br.ReadBL();
    if (content_type == 1) {
        if (primary && cell.type == 0) cell.type = 1;
        (void)ReadCadValue(br, true, primary ? &cell : nullptr);
    } else if (content_type == 4 && primary && cell.type == 0) {
        cell.type = 2;
    }
    const std::int32_t num_attrs = br.ReadBL();
    if (num_attrs < 0 || num_attrs > 5000) throw io::BitStreamError("TABLE 格属性枚越界");
    for (std::int32_t i = 0; i < num_attrs; ++i) {
        (void)br.ReadTV();
        (void)br.ReadBL();
    }
    if (shape != nullptr) shape->attr_count += num_attrs;
    if (br.ReadBS() != 0) {
        const std::int64_t cf_flags = SkipContentFormatThin(br);
        if (shape != nullptr) {
            shape->has_content_format = true;
            shape->content_format_property_override_flags = cf_flags;
        }
    }
}

TableCell ReadCellR2010(io::BitReader& br, CellShape* shape = nullptr) {
    TableCell cell;
    cell.type = 0;
    cell.cell_flag_override = br.ReadBL();
    cell.tooltip = br.ReadTV();
    (void)br.ReadBL();
    const std::int32_t nd = br.ReadBL();
    if (nd < 0 || nd > 5000) throw io::BitStreamError("TABLE 格自定义数据枚越界");
    for (std::int32_t i = 0; i < nd; ++i) {
        const std::string name = br.ReadTV();
        TableCell carrier;
        (void)ReadCadValue(br, true, &carrier);
        TableCustomItem item;
        item.name = name;
        item.data_type = carrier.value_data_type;
        item.value_flags = carrier.value_format_flags;
        item.long_value = carrier.long_placeholder;
        item.double_value = carrier.double_placeholder;
        item.text = carrier.text;
        cell.custom_data.push_back(std::move(item));
    }
    const std::int32_t has_link = br.ReadBL();
    if (has_link != 0) {
        (void)br.ReadBL();
        (void)br.ReadBL();
        (void)br.ReadBL();
    }
    if (shape != nullptr) shape->has_data_link = (has_link != 0);
    const std::int32_t ncc = br.ReadBL();
    if (ncc < 0 || ncc > 5000) throw io::BitStreamError("TABLE 格内容枚越界");
    for (std::int32_t i = 0; i < ncc; ++i) ReadCellContent(br, cell, i == 0, shape);
    SkipCellStyle(br, shape != nullptr ? &shape->cell_style : nullptr);
    (void)br.ReadBL();
    if (br.ReadBL() != 0) {
        if (shape != nullptr) shape->has_geom_data = true;

        (void)br.ReadBL();
        (void)br.ReadBD();
        (void)br.ReadBD();
        const std::int32_t ng = br.ReadBL();
        if (ng < 0 || ng > 5000) throw io::BitStreamError("TABLE 几何枚越界");
        for (std::int32_t i = 0; i < ng; ++i) {
            double x = 0.0, y = 0.0, z = 0.0;
            br.Read3BD(x, y, z);
            br.Read3BD(x, y, z);
            (void)br.ReadBD();
            (void)br.ReadBD();
            (void)br.ReadBD();
            (void)br.ReadBD();
            (void)br.ReadBL();
        }
    }
    return cell;
}

void ReadCellContentThin(io::BitReader& br, TableCell& cell, bool primary) {
    const std::int32_t content_type = br.ReadBL();
    if (content_type == 1) {
        if (primary && cell.type == 0) cell.type = 1;
        (void)ReadCadValue(br, false, primary ? &cell : nullptr);
    } else if (content_type == 4 && primary && cell.type == 0) {
        cell.type = 2;
    }
    const std::int32_t num_attrs = br.ReadBL();
    if (num_attrs < 0 || num_attrs > 5000) throw io::BitStreamError("TABLE 格属性枚越界");
    for (std::int32_t i = 0; i < num_attrs; ++i) {
        (void)br.ReadTV();
        (void)br.ReadBL();
    }
    if (br.ReadBS() != 0) SkipContentFormatThin(br);
}

TableCell ReadCellThin(io::BitReader& br) {
    TableCell cell;
    cell.type = 0;
    (void)br.ReadBL();
    cell.tooltip = br.ReadTV();
    (void)br.ReadBL();
    const std::int32_t nd = br.ReadBL();
    if (nd < 0 || nd > 5000) throw io::BitStreamError("TABLE 格自定义数据枚越界");
    for (std::int32_t i = 0; i < nd; ++i) {
        TableCustomItem item;
        item.name = br.ReadTV();
        TableCell carrier;
        (void)ReadCadValue(br, false, &carrier);
        item.data_type = carrier.value_data_type;
        item.value_flags = carrier.value_format_flags;
        item.long_value = carrier.long_placeholder;
        item.double_value = carrier.double_placeholder;
        item.text = carrier.text;
        cell.custom_data.push_back(std::move(item));
    }
    if (br.ReadBL() != 0) {
        (void)br.ReadBL();
        (void)br.ReadBL();
        (void)br.ReadBL();
    }
    const std::int32_t ncc = br.ReadBL();
    if (ncc < 0 || ncc > 5000) throw io::BitStreamError("TABLE 格内容枚越界");
    for (std::int32_t i = 0; i < ncc; ++i) ReadCellContentThin(br, cell, i == 0);
    SkipCellStyle(br);
    (void)br.ReadBL();
    if (br.ReadBL() != 0) {

        (void)br.ReadBL();
        (void)br.ReadBD();
        (void)br.ReadBD();
        const std::int32_t ng = br.ReadBL();
        if (ng < 0 || ng > 5000) throw io::BitStreamError("TABLE 几何枚越界");
        for (std::int32_t i = 0; i < ng; ++i) {
            double x = 0.0, y = 0.0, z = 0.0;
            br.Read3BD(x, y, z);
            br.Read3BD(x, y, z);
            (void)br.ReadBD();
            (void)br.ReadBD();
            (void)br.ReadBD();
            (void)br.ReadBD();
            (void)br.ReadBL();
        }
    }
    return cell;
}

namespace {

struct AxisWalkResult {
    std::vector<io::HandleReference> refs;
    bool closed = false;
};

AxisWalkResult WalkHandleAxis(std::span<const std::uint8_t> data, std::int64_t axis_start,
                              std::int64_t end_bit, bool stop_on_any_code0) {
    AxisWalkResult out;
    const std::int64_t total_bits = static_cast<std::int64_t>(data.size()) * 8;
    if (axis_start < 0 || axis_start >= total_bits) return out;
    if (end_bit > total_bits) end_bit = total_bits;
    io::BitReader hb(data);
    hb.SeekBits(axis_start);
    for (int i = 0; i < 8192; ++i) {
        const std::int64_t peek = hb.BitPosition();
        if (peek + 8 > end_bit) break;
        const std::uint8_t rc = hb.ReadRC();
        const std::int64_t bits = 8 + static_cast<std::int64_t>(rc & 0x0F) * 8;
        if (peek + bits > end_bit) {
            out.closed = true;
            break;
        }
        std::uint64_t val = 0;
        for (int k = 0; k < (rc & 0x0F); ++k) val = (val << 8) | hb.ReadRC();
        const int code = rc >> 4;
        if (code == 0 && (stop_on_any_code0 || val == 0)) {
            out.closed = true;
            break;
        }
        out.refs.push_back(io::HandleReference{code, val});
        if (end_bit - hb.BitPosition() < 8) {
            out.closed = true;
            break;
        }
    }
    return out;
}

std::int64_t TableAxisStartBit(std::span<const std::uint8_t> data, std::int64_t handle_stream_start,
                               DwgVersion version, const CommonEntityData& common,
                               std::uint64_t own) {
    std::int64_t after_common = 0;
    EntityHandle ltype = 0;
    (void)ReadEntityLayerHandle(data, handle_stream_start, version, common, own, &after_common,
                                &ltype);
    return after_common;
}

void CaptureTableXdic(std::span<const std::uint8_t> data, std::int64_t handle_stream_start,
                      DwgVersion version, const CommonEntityData& common, std::uint64_t own,
                      Table& t) {
    const std::int64_t total_bits = static_cast<std::int64_t>(data.size()) * 8;
    if (handle_stream_start < 0 || handle_stream_start >= total_bits) return;
    io::BitReader hb(data);
    hb.SeekBits(handle_stream_start);
    if (common.ent_mode == 0) (void)hb.ReadHandle();
    const std::uint32_t reactors = common.num_reactors < 10000u ? common.num_reactors : 10000u;
    for (std::uint32_t i = 0; i < reactors; ++i) (void)hb.ReadHandle();
    const bool has_xdic = !IsR2004Plus(version) || !common.is_xdic_missing;
    t.SetHasXdicSlot(has_xdic);
    if (has_xdic) t.SetXdicHandle(hb.ReadHandle().Resolve(own));
}

void BackfillThinTableHandles(std::span<const std::uint8_t> data, std::int64_t axis_start,
                              std::int64_t frame_end_bit, std::int64_t string_start_bit,
                              std::uint64_t own, Table& t) {
    if (axis_start < 0) return;
    std::int64_t hs_end = frame_end_bit;
    if (string_start_bit > axis_start && string_start_bit < hs_end) hs_end = string_start_bit;
    const auto axis = WalkHandleAxis(data, axis_start, hs_end, false).refs;
    if (axis.size() >= 2) {
        t.SetBlockHeaderHandle(axis[0].Resolve(own));
        t.SetTableStyleHandle(axis[1].Resolve(own));
    }
    const auto& cells = t.Cells();
    if (cells.empty()) return;
    std::size_t f10 = 0;
    for (const auto& c : cells)
        if (c.has_text_style_slot) ++f10;
    if (axis.size() != 2 + cells.size() + f10) return;
    std::size_t p = 2;
    for (auto& cell : t.MutableCells()) {
        ++p;
        if (cell.has_text_style_slot) {
            cell.text_style_handle = axis[p].Resolve(own);
            ++p;
        }
    }
}

void AppendStyleShape(std::vector<std::uint8_t>& pred, const CellStyleShape& st) {
    if (st.data_flags == 0) return;
    pred.push_back(5);
    for (std::int32_t i = 0; i < st.borders; ++i) pred.push_back(5);
}

void BackfillThickTableHandles(std::span<const std::uint8_t> data, std::int64_t axis_start,
                               std::int64_t frame_end_bit, std::uint64_t own, Table& t,
                               const std::vector<std::uint8_t>& pred,
                               const std::vector<std::pair<std::size_t, std::size_t>>& cf_slots) {
    if (axis_start < 0) return;
    const auto walk = WalkHandleAxis(data, axis_start, frame_end_bit, true);
    if (!walk.closed) return;
    if (walk.refs.size() != pred.size()) return;
    for (std::size_t i = 0; i < pred.size(); ++i)
        if (walk.refs[i].code != pred[i]) return;
    if (walk.refs.size() >= 2) t.SetBlockHeaderHandle(walk.refs[0].Resolve(own));
    if (!pred.empty() && pred.back() == 5) t.SetTableStyleHandle(walk.refs.back().Resolve(own));
    for (const auto& [slot, cell_index] : cf_slots) {
        if (slot >= walk.refs.size() || cell_index >= t.MutableCells().size()) continue;
        const EntityHandle style = walk.refs[slot].Resolve(own);
        if (style != 0) t.MutableCells()[cell_index].text_style_handle = style;
    }
}

}

std::unique_ptr<Entity> ReadTablePreR2010(io::BitReader& br, DwgVersion version,
                                          std::uint64_t handle, std::int64_t handle_stream_start,
                                          const CommonEntityData& common,
                                          std::int64_t frame_end_bits) {
    auto table = std::make_unique<Table>(handle);
    const bool r2007_plus = IsR2007Plus(version);

    double ix = 0.0, iy = 0.0, iz = 0.0;
    br.Read3BD(ix, iy, iz);
    table->SetPosition(Vec2{ix, iy});
    table->SetElevation(iz);
    double sx = 1.0, sy = 1.0, sz = 1.0;
    switch (br.ReadBB()) {
        case 0:
            sx = br.ReadRD();
            sy = br.ReadDD(sx);
            sz = br.ReadDD(sx);
            break;
        case 1:
            sy = br.ReadDD(1.0);
            sz = br.ReadDD(1.0);
            break;
        case 2:
            sx = br.ReadRD();
            sy = sx;
            sz = sx;
            break;
        default: break;
    }
    table->SetScale(Vec3{sx, sy, sz});
    table->SetRotation(br.ReadB() ? 0.0 : br.ReadRD());
    double nx = 0.0, ny = 0.0, nz = 1.0;
    br.ReadBE(nx, ny, nz);
    (void)br.ReadB();

    table->SetTableFlag(br.ReadBS());
    double hx = 0.0, hy = 0.0, hz = 0.0;
    br.Read3BD(hx, hy, hz);
    table->SetHorizDirection(Vec2{hx, hy});

    const std::int64_t cols_bl_bit = br.BitPosition();
    const std::int32_t cols = br.ReadBL();
    const std::int64_t rows_bl_bit = br.BitPosition();
    const std::int32_t rows = br.ReadBL();
    if (cols < 0 || cols > 5000 || rows < 0 || rows > 5000) return table;
    table->SetShape(static_cast<std::int16_t>(cols), static_cast<std::int16_t>(rows));
    for (std::int32_t i = 0; i < cols; ++i) table->MutableColWidths().push_back(br.ReadBD());
    const std::int64_t row_heights_bit = br.BitPosition();
    for (std::int32_t i = 0; i < rows; ++i) table->MutableRowHeights().push_back(br.ReadBD());
    const std::int64_t cells_bit = br.BitPosition();

    const std::int64_t limit =
        r2007_plus ? br.StringStreamStartBit() : handle_stream_start;
    if (r2007_plus && limit <= 0) return table;
    const std::int64_t num_cells = static_cast<std::int64_t>(cols) * rows;
    if (num_cells > 250000) return table;
    bool ok = true;
    std::vector<TableCell> cells;
    std::vector<std::int64_t> cell_start_bits;
    cells.reserve(static_cast<std::size_t>(num_cells));
    for (std::int64_t i = 0; ok && i < num_cells; ++i) {
        if (br.BitPosition() + 16 > limit) { ok = false; break; }
        cell_start_bits.push_back(br.BitPosition());
        TableCell cell;
        cell.type = static_cast<std::int16_t>(br.ReadBS());
        cell.edge_flags = static_cast<std::int16_t>(br.ReadRC());
        cell.is_merged_bit = br.BitPosition();
        cell.is_merged_value = br.ReadB();
        cell.is_auto_fit = br.ReadB();
        cell.merged_width_bit = br.BitPosition();
        cell.merged_width = br.ReadBL();
        cell.merged_height_bit = br.BitPosition();
        cell.merged_height = br.ReadBL();
        cell.rotation = br.ReadBD();
        switch (cell.type) {
            case 1:

                if (!r2007_plus) cell.text = br.ReadTV();
                break;
            case 2: {
                cell.block_scale = br.ReadBD();
                if (br.ReadB()) {
                    const std::int32_t natts = br.ReadBS();
                    if (natts < 0 || natts > 4096) { ok = false; break; }
                    for (std::int32_t a = 0; a < natts; ++a) {

                        cell.attr_def_handles.push_back(br.ReadHandle().value);
                        (void)br.ReadBS();
                        (void)br.ReadTV();
                    }
                }
                break;
            }
            default: break;
        }
        if (!ok) break;

        if (br.ReadB()) {
            const std::int32_t f = br.ReadBL();
            cell.has_override = true;
            cell.cell_flag_override = f;
            cell.has_text_style_slot = (f & 0x10) != 0;
            cell.virtual_edge_flag = static_cast<std::int16_t>(br.ReadRC());
            if ((f & 0x00001) != 0) { cell.alignment_bit = br.BitPosition(); cell.has_alignment = true; cell.alignment = br.ReadBS(); }
            if ((f & 0x00002) != 0) { cell.bg_fill_none_bit = br.BitPosition(); cell.has_bg_fill_none = true; cell.bg_fill_none = br.ReadB(); }
            if ((f & 0x00004) != 0) { cell.has_bg_color = true; (void)ReadCmcColor(br); }
            if ((f & 0x00008) != 0) (void)ReadCmcColor(br);
            if ((f & 0x00020) != 0) { cell.text_height_bit = br.BitPosition(); cell.has_text_height = true; cell.text_height = br.ReadBD(); }
            if ((f & 0x00040) != 0) (void)ReadCmcColor(br);
            if ((f & 0x00400) != 0) { cell.edge_slots[0] = {true, br.ReadBS()}; }
            if ((f & 0x04000) != 0) { cell.edge_slots[4] = {true, br.ReadBS()}; }
            if ((f & 0x00080) != 0) (void)ReadCmcColor(br);
            if ((f & 0x00800) != 0) { cell.edge_slots[1] = {true, br.ReadBS()}; }
            if ((f & 0x08000) != 0) { cell.edge_slots[5] = {true, br.ReadBS()}; }
            if ((f & 0x00100) != 0) (void)ReadCmcColor(br);
            if ((f & 0x01000) != 0) { cell.edge_slots[2] = {true, br.ReadBS()}; }
            if ((f & 0x10000) != 0) { cell.edge_slots[6] = {true, br.ReadBS()}; }
            if ((f & 0x00200) != 0) (void)ReadCmcColor(br);
            if ((f & 0x02000) != 0) { cell.edge_slots[3] = {true, br.ReadBS()}; }
            if ((f & 0x20000) != 0) { cell.edge_slots[7] = {true, br.ReadBS()}; }
        }

        if (r2007_plus) {
            (void)br.ReadBL();
            const std::int32_t ff = br.ReadBL();
            const std::int32_t dt = br.ReadBL();
            cell.value_format_flags = ff;
            cell.value_data_type = dt;
            switch (dt) {
                case 0: break;
                case 1:
                case 512: cell.long_placeholder = br.ReadBL(); break;
                case 2: cell.double_placeholder = br.ReadBD(); break;
                case 4: {
                    const std::int32_t len = br.ReadBS();
                    if (len < 0 || len > 0x10000) { ok = false; break; }
                    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(len));
                    for (auto& b : bytes) b = br.ReadRC();
                    cell.text.clear();
                    for (std::int32_t k = 0; k + 1 < len; k += 2) {
                        const char16_t ch = static_cast<char16_t>(bytes[k] | (bytes[k + 1] << 8));
                        if (ch == u'\0') break;
                        if (ch >= 0xD800 && ch <= 0xDFFF) continue;
                        if (ch < 0x80) {
                            cell.text.push_back(static_cast<char>(ch));
                        } else if (ch < 0x800) {
                            cell.text.push_back(static_cast<char>(0xC0 | (ch >> 6)));
                            cell.text.push_back(static_cast<char>(0x80 | (ch & 0x3F)));
                        } else {
                            cell.text.push_back(static_cast<char>(0xE0 | (ch >> 12)));
                            cell.text.push_back(static_cast<char>(0x80 | ((ch >> 6) & 0x3F)));
                            cell.text.push_back(static_cast<char>(0x80 | (ch & 0x3F)));
                        }
                    }
                    break;
                }
                case 8: {
                    const std::int32_t szb = br.ReadBL();
                    if (szb < 0 || szb > 0x10000) { ok = false; break; }
                    for (std::int32_t k = 0; k < szb; ++k) (void)br.ReadRC();
                    break;
                }
                case 16: if (br.ReadBL() > 0) { (void)br.ReadRD(); (void)br.ReadRD(); } break;
                case 32: if (br.ReadBL() > 0) { (void)br.ReadRD(); (void)br.ReadRD(); (void)br.ReadRD(); } break;
                case 64: break;
                default: ok = false; break;
            }
            if (!ok) break;
            const std::int32_t unit = br.ReadBL();
            cell.value_unit_type = unit;
            (void)br.ReadTV();
            if (unit != 12) cell.formatted_value = br.ReadTV();
        }
        if (br.BitPosition() > limit) { ok = false; break; }
        cells.push_back(std::move(cell));
    }

    if (ok) {
        const std::int64_t cells_end_bit = br.BitPosition();
        table->SetColsBlBit(cols_bl_bit);
        table->SetRowShrinkAnchors(rows_bl_bit, row_heights_bit, cells_bit, cells_end_bit,
                                   TableAxisStartBit(br.Data(), handle_stream_start, version,
                                                     common, handle),
                                   handle_stream_start);
        if (br.ReadB()) {
            TableStyleOverrideCapture so;
            so.flag = br.ReadBL();
            const std::int32_t f = so.flag;
            if ((f & 0x00001) != 0) { so.has_title_suppressed = true; so.title_suppressed = br.ReadB(); }

            if ((f & 0x00004) != 0) { so.has_flow_direction = true; so.flow_direction = static_cast<std::int16_t>(br.ReadBS()); }
            if ((f & 0x00008) != 0) { so.has_horz_cell_margin = true; so.horz_cell_margin = br.ReadBD(); }
            if ((f & 0x0010) != 0) { so.has_vert_cell_margin = true; so.vert_cell_margin = br.ReadBD(); }
            if ((f & 0x0020) != 0) so.title_row_color = ReadCmcColor(br);
            if ((f & 0x0040) != 0) so.header_row_color = ReadCmcColor(br);
            if ((f & 0x0080) != 0) so.data_row_color = ReadCmcColor(br);
            if ((f & 0x0100) != 0) { so.has_title_fill_none = true; so.title_fill_none = br.ReadB(); }
            if ((f & 0x0200) != 0) { so.has_header_fill_none = true; so.header_fill_none = br.ReadB(); }
            if ((f & 0x0400) != 0) { so.has_data_fill_none = true; so.data_fill_none = br.ReadB(); }
            if ((f & 0x0800) != 0) so.title_fill_color = ReadCmcColor(br);
            if ((f & 0x1000) != 0) so.header_fill_color = ReadCmcColor(br);
            if ((f & 0x2000) != 0) so.data_fill_color = ReadCmcColor(br);
            if ((f & 0x4000) != 0) { so.has_title_row_alignment = true; so.title_row_alignment = static_cast<std::int16_t>(br.ReadBS()); }
            if ((f & 0x8000) != 0) { so.has_header_row_alignment = true; so.header_row_alignment = static_cast<std::int16_t>(br.ReadBS()); }
            if ((f & 0x10000) != 0) { so.has_data_row_alignment = true; so.data_row_alignment = static_cast<std::int16_t>(br.ReadBS()); }
            if ((f & 0x100000) != 0) { so.has_title_row_height = true; so.title_row_height = br.ReadBD(); }
            if ((f & 0x200000) != 0) { so.has_header_row_height = true; so.header_row_height = br.ReadBD(); }
            if ((f & 0x400000) != 0) { so.has_data_row_height = true; so.data_row_height = br.ReadBD(); }
            table->SetStyleOverride(std::move(so));
        }
        for (int g = 0; g < 3; ++g) {
            if (!br.ReadB()) continue;
            const std::int32_t bf = br.ReadBL();
            for (int b = 0; b < 18; ++b) {
                if ((bf & (1 << b)) == 0) continue;
                if (g == 0) SkipCmc(br);
                else (void)br.ReadBS();
            }
        }
        if (br.BitPosition() != limit) ok = false;
    }

    if (ok) {
        table->MutableCells() = std::move(cells);
        table->SetCellStartBits(std::move(cell_start_bits));
    }

    CaptureTableXdic(br.Data(), handle_stream_start, version, common, handle, *table);
    BackfillThinTableHandles(br.Data(),
                             TableAxisStartBit(br.Data(), handle_stream_start, version, common,
                                               handle),
                             frame_end_bits, br.StringStreamStartBit(), handle, *table);
    return table;
}

std::unique_ptr<Entity> ReadTable(io::BitReader& br, DwgVersion version, std::uint64_t handle,
                                  std::int64_t handle_stream_start, const CommonEntityData& common,
                                  std::int64_t frame_end_bits) {

    if (static_cast<std::uint16_t>(version) < static_cast<std::uint16_t>(DwgVersion::kAc1024))
        return ReadTablePreR2010(br, version, handle, handle_stream_start, common, frame_end_bits);
    auto table = std::make_unique<Table>(handle);
    const bool r2013_plus = static_cast<std::uint16_t>(version) >=
                            static_cast<std::uint16_t>(DwgVersion::kAc1027);

    double ix = 0.0, iy = 0.0, iz = 0.0;
    br.Read3BD(ix, iy, iz);
    table->SetPosition(Vec2{ix, iy});
    table->SetElevation(iz);
    double sx = 1.0, sy = 1.0, sz = 1.0;
    const std::uint8_t scale_flag = br.ReadBB();
    switch (scale_flag) {
        case 0:
            sx = br.ReadRD();
            sy = br.ReadDD(sx);
            sz = br.ReadDD(sx);
            break;
        case 1:
            sy = br.ReadDD(1.0);
            sz = br.ReadDD(1.0);
            break;
        case 2:
            sx = br.ReadRD();
            sy = sx;
            sz = sx;
            break;
        default: break;
    }
    table->SetScale(Vec3{sx, sy, sz});
    table->SetRotation(br.ReadBD());
    double nx = 0.0, ny = 0.0, nz = 1.0;
    br.Read3BD(nx, ny, nz);
    const bool has_attribs = br.ReadB();
    if (has_attribs) (void)br.ReadBL();

    (void)br.ReadRC();
    (void)br.ReadBL();
    const std::int64_t head_slot = r2013_plus ? br.ReadBL() : (br.ReadB() ? 1 : 0);
    table->SetHeadVersionSlot(head_slot);
    table->SetTableName(br.ReadTV());
    table->SetDescription(br.ReadTV());

    std::vector<std::uint8_t> pred;
    std::vector<std::pair<std::size_t, std::size_t>> cell_cf_slots;
    pred.push_back(5);
    pred.push_back(4);
    const std::int32_t num_cols = br.ReadBL();
    if (num_cols < 0 || num_cols > 5000) throw io::BitStreamError("TABLE 列数越界");
    for (std::int32_t i = 0; i < num_cols; ++i) {
        (void)br.ReadTV();
        (void)br.ReadBL();
        const std::int32_t nd = br.ReadBL();
        if (nd < 0 || nd > 5000) throw io::BitStreamError("TABLE 列自定义数据枚越界");
        for (std::int32_t j = 0; j < nd; ++j) SkipCustomDataItem(br, true);
        CellStyleShape col_shape;
        SkipCellStyle(br, &col_shape);
        AppendStyleShape(pred, col_shape);
        table->MutableColStyleIds().push_back(br.ReadBL());
        table->MutableColWidths().push_back(br.ReadBD());
    }

    const std::int32_t num_rows = br.ReadBL();
    if (num_rows < 0 || num_rows > 5000) throw io::BitStreamError("TABLE 行数越界");
    std::int32_t total_cells = 0;
    for (std::int32_t i = 0; i < num_rows; ++i) {
        const std::int32_t ncells = br.ReadBL();
        if (ncells < 0 || ncells > 5000 || total_cells + ncells > 250000)
            throw io::BitStreamError("TABLE 格数越界");
        total_cells += ncells;
        for (std::int32_t j = 0; j < ncells; ++j) {
            CellShape sh;
            TableCell cell = ReadCellR2010(br, &sh);
            if (sh.has_data_link) pred.push_back(5);
            if (cell.type == 2) pred.push_back(5);
            for (std::int32_t a = 0; a < sh.attr_count; ++a) pred.push_back(5);
            if (cell.value_data_type == 0x40) pred.push_back(5);
            if (sh.has_content_format) {

                if ((sh.content_format_property_override_flags & 0x40) != 0)
                    cell_cf_slots.emplace_back(pred.size(), table->MutableCells().size());
                pred.push_back(5);
            }
            AppendStyleShape(pred, sh.cell_style);
            if (sh.has_geom_data) pred.push_back(4);
            table->MutableCells().push_back(std::move(cell));
        }
        (void)br.ReadBL();
        const std::int32_t nd = br.ReadBL();
        if (nd < 0 || nd > 5000) throw io::BitStreamError("TABLE 行自定义数据枚越界");
        for (std::int32_t j = 0; j < nd; ++j) SkipCustomDataItem(br, true);
        CellStyleShape row_shape;
        SkipCellStyle(br, &row_shape);
        AppendStyleShape(pred, row_shape);
        table->MutableRowStyleIds().push_back(br.ReadBL());
        table->MutableRowHeights().push_back(br.ReadBD());
    }
    table->SetShape(static_cast<std::int16_t>(num_cols), static_cast<std::int16_t>(num_rows));

    const std::int32_t num_field_refs = br.ReadBL();
    if (num_field_refs < 0 || num_field_refs > 5000)
        throw io::BitStreamError("TABLE 字段引用枚越界");
    for (std::int32_t i = 0; i < num_field_refs; ++i) pred.push_back(5);
    CellStyleShape base_shape;
    SkipCellStyle(br, &base_shape);
    AppendStyleShape(pred, base_shape);

    if (!base_shape.margins.empty()) {
        TableCellStyleCapture base_cap;
        base_cap.margin_override_flags = base_shape.margin_override_flags;
        base_cap.margins = base_shape.margins;
        base_cap.has_content_format = base_shape.has_content_format;
        base_cap.cell_alignment = base_shape.content_alignment;
        base_cap.text_height = base_shape.content_text_height;
        table->MutableBaseCellStyle() = std::move(base_cap);
    }
    pred.push_back(5);
    const std::int32_t num_merged = br.ReadBL();
    if (num_merged < 0 || num_merged > 250000) throw io::BitStreamError("TABLE 合并格枚越界");
    for (std::int32_t i = 0; i < num_merged; ++i) {
        TableMergedCell mg;
        mg.top_row = br.ReadBL();
        mg.left_col = br.ReadBL();
        mg.bottom_row = br.ReadBL();
        mg.right_col = br.ReadBL();
        table->MutableMergedCells().push_back(mg);
    }

    table->SetTailUnknownBs(br.ReadBS());
    double hx = 0.0, hy = 0.0, hz = 0.0;
    br.Read3BD(hx, hy, hz);
    table->SetHorizDirection(Vec2{hx, hy});
    const std::int32_t has_break_data = br.ReadBL();
    if (has_break_data == 1) {
        (void)br.ReadBL();
        (void)br.ReadBL();
        (void)br.ReadBD();
        (void)br.ReadBL();
        (void)br.ReadBL();
        const std::int32_t nh = br.ReadBL();
        if (nh < 0 || nh > 5000) throw io::BitStreamError("TABLE 断高枚越界");
        for (std::int32_t i = 0; i < nh; ++i) {
            br.Read3BD(hx, hy, hz);
            (void)br.ReadBD();
            (void)br.ReadBL();
        }
    }
    const std::int32_t num_break_rows = br.ReadBL();
    if (num_break_rows < 0 || num_break_rows > 5000)
        throw io::BitStreamError("TABLE 断行枚越界");
    for (std::int32_t i = 0; i < num_break_rows; ++i) {
        TableBreakRow row;
        double bx = 0.0, by = 0.0, bz = 0.0;
        br.Read3BD(bx, by, bz);
        row.position = Vec3{bx, by, bz};
        row.start = br.ReadBL();
        row.end = br.ReadBL();
        table->MutableBreakRows().push_back(row);
    }

    table->SetTableFlag(-1);

    CaptureTableXdic(br.Data(), handle_stream_start, version, common, handle, *table);
    BackfillThickTableHandles(br.Data(),
                              TableAxisStartBit(br.Data(), handle_stream_start, version, common,
                                                handle),
                              frame_end_bits, handle, *table, pred, cell_cf_slots);
    return table;
}

}
