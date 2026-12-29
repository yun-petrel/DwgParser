#include "dwg/core/objects/reader/entity_reader.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "entity_reader_families.hpp"
#include "dwg/core/model/entities/object_records.hpp"

namespace dwg::core::objects::families {
namespace {

constexpr std::int32_t kMaxReactors = 100000;
constexpr std::int32_t kMaxSortEntries = 50000;
constexpr double kMaxReasonable = 1e12;

bool R2013Plus(DwgVersion v) noexcept {
    return static_cast<std::uint16_t>(v) >= static_cast<std::uint16_t>(DwgVersion::kAc1027);
}

TableStyleCmcColor ReadObjectCmcValue(io::BitReader& br) {
    TableStyleCmcColor color;
    color.index = br.ReadBS();
    color.rgb = static_cast<std::uint32_t>(br.ReadBL());
    color.flag = br.ReadRC();
    if (color.flag < 4) {
        if ((color.flag & 1) != 0) (void)br.ReadTV();
        if ((color.flag & 2) != 0) (void)br.ReadTV();
    }
    return color;
}

std::uint32_t ReadObjectCmc(io::BitReader& br) {
    return ReadObjectCmcValue(br).rgb;
}

}

bool ReadObjectHead(io::BitReader& br, DwgVersion version, std::uint64_t& own_handle,
                    std::int32_t& reactors, bool& xdic_missing) {
    const auto own = br.ReadHandle();
    own_handle = own.value;
    if (!SkipEed(br)) return false;
    reactors = br.ReadBL();
    if (reactors < 0 || reactors > kMaxReactors) return false;
    xdic_missing = false;
    if (IsR2004Plus(version)) xdic_missing = br.ReadB();
    if (R2013Plus(version)) (void)br.ReadB();
    return true;
}

std::unique_ptr<Entity> ReadScale(io::BitReader& br, DwgVersion version, std::uint64_t handle,
                                  std::int64_t string_area_start, std::int64_t data_end) {
    std::uint64_t own = 0;
    std::int32_t reactors = 0;
    bool xdic_missing = false;
    if (!ReadObjectHead(br, version, own, reactors, xdic_missing)) return nullptr;

    if (IsR2007Plus(version) && string_area_start < 0) return nullptr;

    auto scale = std::make_unique<ScaleObject>(handle);
    const std::int32_t flag = br.ReadBS();
    const std::string name = br.ReadTV();
    const double paper = br.ReadBD();
    const double drawing = br.ReadBD();
    const bool unit_scale = br.ReadB();

    const std::int64_t expected = string_area_start > 0 ? string_area_start : data_end;
    if (data_end <= 0 || br.BitPosition() != expected)
        throw io::BitStreamError("SCALE 停点不闭合（末位未落串区起点/数据区末）");

    if (!IsR2007Plus(version) && name.empty()) return nullptr;
    if (std::isnan(paper) || std::isnan(drawing)) return nullptr;

    scale->SetName(name);
    scale->SetFlag(flag);
    scale->SetPaperUnits(paper);
    scale->SetDrawingUnits(drawing);
    scale->SetIsUnitScale(unit_scale);
    scale->SetClosed(true);
    return scale;
}

namespace {

void WalkVisualStyleFields(io::BitReader& br, bool cmc_bare_index, bool with_bd45,
                           std::int32_t& style_type, std::int32_t& halo_gap,
                           double& brightness) {
    auto bd = [&br] {
        const double v = br.ReadBD();
        if (std::isnan(v) || std::isinf(v) || std::abs(v) > kMaxReasonable)
            throw io::BitStreamError("VISUALSTYLE BD 非法值");
        return v;
    };
    auto cmc = [&] {
        if (cmc_bare_index) {
            const std::int16_t idx = br.ReadBS();
            if (idx < 0 || idx > 257)
                throw io::BitStreamError("VISUALSTYLE CMC 索引越界=" + std::to_string(idx));
        } else {
            const std::uint32_t rgb = ReadObjectCmc(br);
            if ((rgb >> 24) < 0xC0 || (rgb >> 24) > 0xC8)
                throw io::BitStreamError("VISUALSTYLE CMC rgb 高位段非法");
        }
    };

    style_type = br.ReadBL();
    if (style_type < 0 || style_type > 27)
        throw io::BitStreamError("VISUALSTYLE style_type 越界=" + std::to_string(style_type));
    (void)br.ReadBL();
    (void)br.ReadBL();
    (void)br.ReadBL();
    (void)bd();
    (void)bd();
    cmc();
    (void)br.ReadBL();
    (void)br.ReadBL();
    (void)br.ReadBL();
    cmc();
    cmc();
    (void)br.ReadBL();
    (void)bd();
    (void)br.ReadBL();
    cmc();
    (void)bd();
    (void)br.ReadBS();
    (void)br.ReadBS();
    (void)br.ReadBL();
    cmc();
    (void)br.ReadBS();
    halo_gap = br.ReadRC();
    (void)br.ReadBS();
    (void)br.ReadB();
    (void)br.ReadBS();
    (void)br.ReadBS();
    (void)br.ReadBL();
    brightness = static_cast<double>(br.ReadBL());
    (void)br.ReadBL();
    if (with_bd45) {
        const double bd45 = bd();
        if (bd45 < 0.0 || bd45 > 10.0)
            throw io::BitStreamError("VISUALSTYLE bd2007_45 越界=" + std::to_string(bd45));
    }
}

std::string ReadVisualStyleStringFooter(io::BitReader& br, std::int64_t hs) {
    const std::int64_t stream_start = br.BitPosition();
    io::BitReader* saved_stream = br.DetachStringStream();
    std::string desc;
    try {
        desc = br.ReadTV();
    } catch (...) {
        br.AttachStringStream(saved_stream);
        throw;
    }
    br.AttachStringStream(saved_stream);
    const std::uint16_t ss_size = br.ReadRS();
    const bool has_strings = br.ReadB();
    if (!has_strings || br.BitPosition() != stream_start + ss_size + 17 ||
        br.BitPosition() != hs)
        throw io::BitStreamError("VISUALSTYLE 串页脚不闭合（末位未落句柄流起点）");
    if (desc.empty() || desc.size() > 255)
        throw io::BitStreamError("VISUALSTYLE desc 长度非法=" + std::to_string(desc.size()));
    return desc;
}

std::unique_ptr<Entity> ReadVisualStylePreR2010(io::BitReader& br, DwgVersion version,
                                                std::uint64_t handle, std::int64_t hs,
                                                std::int64_t frame_end_bits) {
    if (hs <= br.BitPosition() || hs > frame_end_bits)
        throw io::BitStreamError("VISUALSTYLE 帧界不符（句柄流起点越界）");
    std::uint64_t own = 0;
    std::int32_t reactors = 0;
    bool xdic_missing = false;
    if (!ReadObjectHead(br, version, own, reactors, xdic_missing)) return nullptr;
    if (reactors < 0 || reactors > 8)
        throw io::BitStreamError("VISUALSTYLE num_reactors 越界=" + std::to_string(reactors));

    std::string desc;

    if (!IsR2007Plus(version)) {
        desc = br.ReadTV();
        if (desc.empty() || desc.size() > 255)
            throw io::BitStreamError("VISUALSTYLE 内联 desc 长度非法=" +
                                     std::to_string(desc.size()));
    }

    std::int32_t style_type = 0;
    std::int32_t halo_gap = 0;
    double brightness = 0.0;
    WalkVisualStyleFields(br, version == DwgVersion::kAc1015,
                          version == DwgVersion::kAc1021, style_type,
                          halo_gap, brightness);
    const bool internal_only = br.ReadB();

    if (version == DwgVersion::kAc1021) {
        desc = ReadVisualStyleStringFooter(br, hs);
    } else {

        if (br.BitPosition() != hs)
            throw io::BitStreamError("VISUALSTYLE 停点不闭合（末位未落句柄流起点）");
    }

    auto vs = std::make_unique<VisualStyleObject>(handle);
    vs->SetStyleType(style_type);
    vs->SetDescription(desc);
    vs->SetInternalOnly(internal_only);
    vs->SetDisplayBrightness(brightness);
    vs->SetEdgeHaloGap(halo_gap);
    vs->SetClosed(true);
    return vs;
}

std::unique_ptr<Entity> ReadVisualStyleR2010PlusBody(io::BitReader& br, DwgVersion version,
                                                     std::uint64_t handle,
                                                     std::int64_t string_area_anchor,
                                                     std::int64_t hs) {
    auto vs = std::make_unique<VisualStyleObject>(handle);
    std::int32_t style_type = 0;
    std::int32_t ext_lighting_model = 0;
    bool internal_only = false;
    double brightness = 0.0;
    std::int32_t shadow_type = 0;
    std::int32_t halo_gap = 0;
    bool bd_range_ok = true;
    std::string bd_tag;

    auto read_int = [&br] { (void)br.ReadBS(); };
    auto bl = [&](std::int32_t hi, const char* what) {
        const std::int32_t v = br.ReadBL();
        if (v < 0 || v > hi)
            throw io::BitStreamError(std::string("VISUALSTYLE ") + what + " 越界=" +
                                     std::to_string(v));
        return v;
    };
    auto bs = [&](std::int32_t hi, const char* what) {
        const std::int32_t v = br.ReadBS();
        if (v < 0 || v > hi)
            throw io::BitStreamError(std::string("VISUALSTYLE ") + what + " 越界=" +
                                     std::to_string(v));
        return v;
    };
    auto bd_span = [&](double lo, double hi, const char* what) {
        const double v = br.ReadBD();
        if (std::isnan(v) || std::isinf(v) || std::abs(v) > kMaxReasonable)
            throw io::BitStreamError(std::string("VISUALSTYLE ") + what + " 非法值");
        if (v < lo || v > hi) {
            if (bd_range_ok) bd_tag = what;
            bd_range_ok = false;
        }
        return v;
    };
    auto cmc = [&br] {
        const std::uint32_t rgb = ReadObjectCmc(br);
        if ((rgb >> 24) < 0xC0 || (rgb >> 24) > 0xC8)
            throw io::BitStreamError("VISUALSTYLE CMC rgb 高位段非法");
    };

    style_type = br.ReadBL();
    if (style_type < 0 || style_type > 27)
        throw io::BitStreamError("VISUALSTYLE style_type 越界=" + std::to_string(style_type));
    ext_lighting_model = br.ReadBS();
    internal_only = br.ReadB();

    bl(65535, "face_lighting_model"); read_int();
    bl(65535, "face_lighting_quality"); read_int();
    bl(65535, "face_color_mode"); read_int();
    bs(255, "face_modifier"); read_int();
    bd_span(0.0, 1.0, "face_opacity"); read_int();
    bd_span(0.0, 1000.0, "face_specular"); read_int();
    cmc(); read_int();
    bl(65535, "edge_model"); read_int();
    bl(65535, "edge_style"); read_int();
    cmc(); read_int();
    cmc(); read_int();
    bl(65535, "edge_obscured_ltype"); read_int();
    bl(255, "edge_intersection_ltype"); read_int();
    bd_span(-360.0, 360.0, "edge_crease_angle"); read_int();
    bl(65535, "edge_modifier"); read_int();
    cmc(); read_int();
    bd_span(0.0, 1.0, "edge_opacity"); read_int();
    bl(255, "edge_width"); read_int();
    bl(255, "edge_overhang"); read_int();
    bl(255, "edge_jitter"); read_int();
    cmc(); read_int();
    bl(255, "edge_silhouette_width"); read_int();
    halo_gap = bl(255, "edge_halo_gap"); read_int();
    bl(255, "edge_isolines"); read_int();
    (void)br.ReadB(); read_int();
    bl(65535, "display_settings"); read_int();
    brightness = br.ReadBD();
    if (std::isnan(brightness))
        throw io::BitStreamError("VISUALSTYLE display_brightness=NaN");
    read_int();
    shadow_type = bl(65535, "display_shadow_type"); read_int();

    const std::int64_t fields_end = br.BitPosition();
    std::int64_t stream_start;
    if (R2013Plus(version)) {
        if (string_area_anchor >= fields_end && string_area_anchor < hs) {
            stream_start = string_area_anchor;
        } else {
            stream_start = fields_end + 512;
        }
    } else {
        stream_start = fields_end;
    }
    br.SeekBits(stream_start);

    io::BitReader* saved_stream = br.DetachStringStream();
    std::string desc;
    try {
        desc = br.ReadTV();
        if (R2013Plus(version)) (void)br.ReadTV();
    } catch (...) {
        br.AttachStringStream(saved_stream);
        throw;
    }
    br.AttachStringStream(saved_stream);
    const std::uint16_t ss_size = br.ReadRS();
    const bool has_strings = br.ReadB();
    const bool closed = has_strings && br.BitPosition() == stream_start + ss_size + 17 &&
                        br.BitPosition() == hs;
    if (!closed) throw io::BitStreamError("VISUALSTYLE 串页脚不闭合（末位未落句柄流起点）");
    if (desc.empty() || desc.size() > 255)
        throw io::BitStreamError("VISUALSTYLE desc 长度非法=" + std::to_string(desc.size()));

    vs->SetStyleType(style_type);
    vs->SetDescription(desc);
    vs->SetExtLightingModel(ext_lighting_model);
    vs->SetInternalOnly(internal_only);
    vs->SetDisplayBrightness(brightness);
    vs->SetDisplayShadowType(shadow_type);
    vs->SetEdgeHaloGap(halo_gap);
    vs->SetClosed(true);
    if (!bd_range_ok) vs->SetBdOutOfSpanField(bd_tag);
    return vs;
}

}

std::unique_ptr<Entity> ReadVisualStyle(io::BitReader& br, DwgVersion version,
                                        std::uint64_t handle, std::int64_t string_area_anchor,
                                        std::int64_t data_end, std::int64_t frame_end_bits) {
    if (!IsR2010Plus(version))
        return ReadVisualStylePreR2010(br, version, handle, data_end, frame_end_bits);

    const std::int64_t hs = data_end;
    if (hs <= br.BitPosition() || hs > frame_end_bits)
        throw io::BitStreamError("VISUALSTYLE 帧界不符（句柄流起点越界）");
    std::uint64_t own = 0;
    std::int32_t reactors = 0;
    bool xdic_missing = false;
    if (!ReadObjectHead(br, version, own, reactors, xdic_missing)) return nullptr;
    if (reactors < 0 || reactors > 8)
        throw io::BitStreamError("VISUALSTYLE num_reactors 越界=" + std::to_string(reactors));
    const std::int64_t body_start = br.BitPosition();

    try {
        return ReadVisualStyleR2010PlusBody(br, version, handle, string_area_anchor, hs);
    } catch (const io::BitStreamError& ex) {

        try {
            br.SeekBits(body_start);
            std::int32_t style_type = 0;
            std::int32_t halo_gap = 0;
            double brightness = 0.0;
            WalkVisualStyleFields(br, false, true,
                                  style_type, halo_gap, brightness);
            const bool internal_only = br.ReadB();
            const std::string desc = ReadVisualStyleStringFooter(br, hs);
            auto vs = std::make_unique<VisualStyleObject>(handle);
            vs->SetStyleType(style_type);
            vs->SetDescription(desc);
            vs->SetInternalOnly(internal_only);
            vs->SetDisplayBrightness(brightness);
            vs->SetEdgeHaloGap(halo_gap);
            vs->SetClosed(true);
            return vs;
        } catch (const io::BitStreamError&) {
            throw io::BitStreamError(std::string("VISUALSTYLE R2010+ 与旧体走查均不过: ") +
                                     ex.what());
        }
    }
}

std::unique_ptr<Entity> ReadSortentsTable(io::BitReader& br, DwgVersion version,
                                          std::uint64_t handle, std::int64_t handle_stream_start,
                                          std::int64_t frame_end_bits) {
    std::uint64_t own = 0;
    std::int32_t reactors = 0;
    bool xdic_missing = false;
    if (!ReadObjectHead(br, version, own, reactors, xdic_missing)) return nullptr;
    const std::uint64_t owner = own != 0 ? own : handle;

    auto table = std::make_unique<SortentsTableObject>(handle);
    const std::int32_t num_ents = br.ReadBL();
    if (num_ents < 0 || num_ents > kMaxSortEntries)
        throw io::BitStreamError("SORTENTSTABLE num_ents 越界=" + std::to_string(num_ents));
    std::vector<std::uint64_t> sort_ents;
    sort_ents.reserve(static_cast<std::size_t>(num_ents));
    for (std::int32_t i = 0; i < num_ents; ++i)
        sort_ents.push_back(br.ReadHandle().Resolve(owner));
    bool has_strings = false;
    if (IsR2007Plus(version)) has_strings = br.ReadB();
    table->SetStringStreamPresent(has_strings);

    if (handle_stream_start < 0 || br.BitPosition() != handle_stream_start)
        throw io::BitStreamError("SORTENTSTABLE 停点不闭合（末位未落句柄流起点）");
    table->SetSortEntityHandles(std::move(sort_ents));
    table->SetClosed(true);

    try {
        io::BitReader hb(br.Data());
        hb.SeekBits(handle_stream_start);
        (void)hb.ReadHandle();
        for (std::int32_t i = 0; i < reactors; ++i) (void)hb.ReadHandle();
        if (!IsR2004Plus(version) || !xdic_missing) (void)hb.ReadHandle();
        const std::uint64_t block_owner = hb.ReadHandle().Resolve(owner);
        std::vector<std::uint64_t> ents;
        ents.reserve(static_cast<std::size_t>(num_ents));
        for (std::int32_t i = 0; i < num_ents; ++i) ents.push_back(hb.ReadHandle().Resolve(owner));
        if (hb.BitPosition() > frame_end_bits)
            throw io::BitStreamError("SORTENTSTABLE ents 越帧");
        table->SetBlockOwnerHandle(block_owner);
        table->SetEntityHandles(std::move(ents));
        table->SetEntriesCaptured(true);
    } catch (const io::BitStreamError&) {
        table->SetEntriesCaptured(false);
    }
    return table;
}

void SkipCellStyle(io::BitReader& br, CellStyleShape* shape = nullptr);

namespace {

bool ReadRichCellStyle(io::BitReader& br, TableStyleCellStyle& out) {
    out = TableStyleCellStyle{};
    out.type = br.ReadBL();
    out.data_flags = br.ReadBS();
    if (out.data_flags == 0) return true;

    out.property_override_flags = br.ReadBL();
    out.merge_flags = br.ReadBL();
    out.background_color = ReadObjectCmcValue(br);
    out.content_layout = br.ReadBL();

    out.has_content_format = true;
    auto& cf = out.content_format;
    cf.property_override_flags = br.ReadBL();
    cf.property_flags = br.ReadBL();
    cf.value_data_type = br.ReadBL();
    cf.value_unit_type = br.ReadBL();
    if (cf.value_data_type < 0 || cf.value_data_type > 1024 ||
        cf.value_unit_type < 0 || cf.value_unit_type > 200) {
        return false;
    }
    cf.value_format_string = br.ReadTV();
    cf.rotation = br.ReadBD();
    cf.block_scale = br.ReadBD();
    cf.cell_alignment = br.ReadBL();
    cf.content_color = ReadObjectCmcValue(br);
    cf.value_style = br.ReadTV();
    cf.text_height = br.ReadBD();
    if (std::isnan(cf.text_height) || cf.text_height < 0.0 || cf.text_height > 1e6) {
        return false;
    }

    out.margin_override_flags = br.ReadBS();
    if (out.margin_override_flags != 0) {
        out.margins.reserve(6);
        for (int i = 0; i < 6; ++i) out.margins.push_back(br.ReadBD());
    }

    out.num_borders = br.ReadBL();
    if (out.num_borders < 0 || out.num_borders > 6) return false;
    out.borders.reserve(static_cast<std::size_t>(out.num_borders));
    for (int k = 0; k < out.num_borders; ++k) {
        TableStyleBorder border;
        border.index_mask = br.ReadBL();
        if (border.index_mask != 0) {
            border.border_overrides = br.ReadBL();
            border.visible = br.ReadBL();
            border.color = ReadObjectCmcValue(br);
            border.line_weight = br.ReadBL();
            border.border_line_type = br.ReadBL();
            border.double_line_spacing = br.ReadBD();
        }
        out.borders.push_back(std::move(border));
    }
    return true;
}

void CopyRichCellStyleToRow(TableStyleRow& row, const TableStyleCellStyle& style) {
    row.text_height = style.content_format.text_height;
    row.alignment = style.content_format.cell_alignment;
    row.data_type = style.content_format.value_data_type;
    row.unit_type = style.content_format.value_unit_type;
    row.text_color = style.content_format.content_color;
    row.fill_color = style.background_color;
    const std::size_t count = std::min<std::size_t>(6, style.borders.size());
    for (std::size_t k = 0; k < count; ++k) {
        const auto& border = style.borders[k];
        row.border_line_weights[k] = border.line_weight;
        row.border_colors[k] = border.color;
        row.border_visibilities[k] = border.visible != 0;
    }
}

void ReadRowStyle(io::BitReader& br, bool with_r07a, TableStyleRow& row) {
    row = TableStyleRow{};
    row.text_height = br.ReadBD();
    row.alignment = br.ReadBS();
    row.text_color = ReadObjectCmcValue(br);
    row.fill_color = ReadObjectCmcValue(br);
    row.has_background = br.ReadB();
    for (int k = 0; k < 6; ++k) {
        row.border_line_weights[k] = br.ReadBS();
        row.border_visibilities[k] = br.ReadB();
        row.border_colors[k] = ReadObjectCmcValue(br);
    }
    if (with_r07a) {
        row.data_type = br.ReadBL();
        row.unit_type = br.ReadBL();
    }
}

}

std::unique_ptr<Entity> ReadTableStyle(io::BitReader& br, DwgVersion version,
                                       std::uint64_t handle, std::int64_t string_area_start,
                                       std::int64_t handle_stream_start) {
    std::uint64_t own = 0;
    std::int32_t reactors = 0;
    bool xdic_missing = false;
    if (!ReadObjectHead(br, version, own, reactors, xdic_missing)) return nullptr;

    if (IsR2007Plus(version) && string_area_start < 0) return nullptr;

    auto style = std::make_unique<TableStyleObject>(handle);

    bool rich = false;
    std::int32_t rich_flags = 0;
    if (IsR2010Plus(version)) {
        io::BitReader probe(br.Data());
        probe.SeekBits(br.BitPosition());
        const std::uint8_t rc = probe.ReadRC();
        const std::int32_t bl1 = probe.ReadBL();
        const std::int32_t bl2 = probe.ReadBL();
        if (rc == 0 && bl1 >= 0 && bl1 <= 1024 && bl2 == 101) {
            rich = true;
            rich_flags = bl1;
        }
    }

    if (rich) {

        const std::string name = br.ReadTV();
        (void)br.ReadRC();
        const std::int32_t flags = br.ReadBL();
        (void)br.ReadBL();
        TableStyleCellStyle base_style;
        const bool base_ok = ReadRichCellStyle(br, base_style);
        (void)br.ReadBL();
        (void)br.ReadBL();
        std::int32_t num_ovr = br.ReadBL();
        if (num_ovr < 0 || num_ovr > 8) num_ovr = -1;
        int captured = 0;
        std::array<bool, 3> row_mapped{};
        for (std::int32_t i = 0; i < num_ovr; ++i) {
            const std::int32_t bl3 = br.ReadBL();
            TableStyleCellStyle ovr;
            if (!ReadRichCellStyle(br, ovr)) break;
            (void)br.ReadBL();
            (void)br.ReadBL();
            style->AddOverrideCellStyle(bl3, ovr);
            if (bl3 >= 1 && bl3 <= 3 && !row_mapped[static_cast<std::size_t>(bl3 - 1)]) {
                TableStyleRow row;
                CopyRichCellStyleToRow(row, ovr);

                const std::size_t slot = bl3 == 3 ? 0u : static_cast<std::size_t>(bl3);
                style->SetRow(slot, std::move(row));
                row_mapped[static_cast<std::size_t>(bl3 - 1)] = true;
            }
            ++captured;
        }

        if (handle_stream_start > 0 && br.BitPosition() <= handle_stream_start) {
            io::BitReader hb(br.Data());
            hb.SeekBits(handle_stream_start);
            (void)hb.ReadHandle();
            for (std::int32_t i = 0; i < reactors; ++i) (void)hb.ReadHandle();
            if (!IsR2004Plus(version) || !xdic_missing) (void)hb.ReadHandle();
        }
        style->SetName(name);
        style->SetFlags(flags);
        if (base_ok) {
            if (base_style.margins.size() >= 2) {
                style->SetVerticalCellMargin(base_style.margins[0]);
                style->SetHorizontalCellMargin(base_style.margins[1]);
            }
            style->SetBaseCellStyle(base_style);
        }
        style->SetCapturedCellStyles(captured + (base_ok ? 1 : 0));

        const std::int64_t rich_anchor = string_area_start > 0 ? string_area_start
                                                               : handle_stream_start;
        const bool closed = base_ok && num_ovr >= 0 && captured == num_ovr &&
                            rich_anchor > 0 && br.BitPosition() == rich_anchor;
        style->SetClosed(closed);
        style->SetCaptured(false);
        style->SetValuesCommitted(closed);
        return style;
    }

    const std::string name = br.ReadTV();
    const std::int32_t flow = br.ReadBS();
    const std::int32_t flags = br.ReadBS();
    const double horizontal_margin = br.ReadBD();
    const double vertical_margin = br.ReadBD();

    if (!std::isfinite(horizontal_margin) || std::abs(horizontal_margin) > kMaxReasonable ||
        !std::isfinite(vertical_margin) || std::abs(vertical_margin) > kMaxReasonable)
        return nullptr;
    const bool title_suppressed = br.ReadB();
    const bool header_suppressed = br.ReadB();

    int captured = 0;
    for (int i = 0; i < 3; ++i) {
        try {
            TableStyleRow row;
            ReadRowStyle(br, IsR2007Plus(version), row);
            style->SetRow(static_cast<std::size_t>(i), std::move(row));
            ++captured;
        } catch (const io::BitStreamError&) {
            break;
        }
    }
    const std::int64_t anchor =
        IsR2007Plus(version) ? string_area_start : handle_stream_start;
    const bool closed = captured == 3 && anchor > 0 && br.BitPosition() == anchor;

    style->SetName(name);
    style->SetFlags(flags);
    style->SetFlowDirection(flow);
    style->SetHorizontalCellMargin(horizontal_margin);
    style->SetVerticalCellMargin(vertical_margin);
    style->SetTitleSuppressed(title_suppressed);
    style->SetHeaderSuppressed(header_suppressed);
    style->SetCapturedCellStyles(captured);
    style->SetClosed(closed);
    style->SetCaptured(closed);
    style->SetValuesCommitted(false);
    return style;
}

}
