#include "dwg/core/objects/reader/entity_reader.hpp"

#include <array>
#include <cmath>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/model/entities/symbol_tables.hpp"
#include "dwg/core/objects/object_frame.hpp"
#include "dwg/core/version.hpp"

#include "entity_reader_families.hpp"

namespace dwg::core::objects {
namespace {

using families::SkipEed;

bool ReadDoubles(io::BitReader& br, int n) {
    for (int i = 0; i < n; ++i) {
        if (std::isnan(br.ReadBD())) return false;
    }
    return true;
}

bool ReadRdPair(io::BitReader& br) {
    return !std::isnan(br.ReadRD()) && !std::isnan(br.ReadRD());
}

}

std::unique_ptr<Entity> WalkLayoutRecord(io::BitReader& br, const DwgVersion version,
                                         const std::uint64_t handle,
                                         const std::int64_t data_anchor_bits,
                                         const std::int64_t frame_end_bits,
                                         const std::int64_t string_stream_start) {
    auto obj = std::make_unique<LayoutRecordObject>(handle, kLayoutTypeCode);
    const bool is_r2000 = version == DwgVersion::kAc1015;
    const bool r2007_plus = IsR2007Plus(version);

    (void)br.ReadHandle();
    if (!SkipEed(br)) return nullptr;
    const std::int64_t num_reactors = br.ReadBL();
    if (num_reactors < 0 || num_reactors > 100'000) return nullptr;
    bool xdic_missing = false;
    if (!is_r2000) xdic_missing = br.ReadB();
    if (version >= DwgVersion::kAc1027) (void)br.ReadB();

    bool bad = false;

    std::string printer, paper, media, stylesheet, layout_name;
    auto read_tv = [&](std::string& sink) {
        std::string v = br.ReadTV();
        if (v.empty() && br.BitPosition() > data_anchor_bits) bad = true;
        sink = std::move(v);
    };
    read_tv(printer);
    read_tv(paper);
    (void)br.ReadBS();
    if (!ReadDoubles(br, 6)) bad = true;
    read_tv(media);
    if (!ReadDoubles(br, 2)) bad = true;
    (void)br.ReadBS();
    (void)br.ReadBS();
    (void)br.ReadBS();
    if (!ReadDoubles(br, 2)) bad = true;
    if (!ReadDoubles(br, 2)) bad = true;
    if (is_r2000) {
        if (!ReadDoubles(br, 2)) bad = true;
    }
    if (!ReadDoubles(br, 2)) bad = true;
    if (!is_r2000) read_tv(stylesheet);
    (void)br.ReadBS();
    if (!ReadDoubles(br, 1)) bad = true;
    if (!ReadDoubles(br, 2)) bad = true;
    if (!is_r2000) {
        (void)br.ReadBS();
        (void)br.ReadBS();
        (void)br.ReadBS();
    }
    obj->SetLayoutNameBit(br.BitPosition());
    read_tv(layout_name);
    obj->SetTabOrder(br.ReadBS());
    obj->SetLayoutFlags(br.ReadBS());
    if (!ReadDoubles(br, 3)) bad = true;
    if (!ReadRdPair(br)) bad = true;
    if (!ReadRdPair(br)) bad = true;
    if (!ReadDoubles(br, 9)) bad = true;
    if (!ReadDoubles(br, 1)) bad = true;
    (void)br.ReadBS();
    Vec3 extmin{br.ReadBD(), br.ReadBD(), br.ReadBD()};
    Vec3 extmax{br.ReadBD(), br.ReadBD(), br.ReadBD()};
    if (std::isnan(extmin.x) || std::isnan(extmin.y) || std::isnan(extmin.z) ||
        std::isnan(extmax.x) || std::isnan(extmax.y) || std::isnan(extmax.z))
        bad = true;
    obj->SetExtMin(extmin);
    obj->SetExtMax(extmax);
    std::int64_t num_viewports = -1;
    if (!is_r2000) {
        num_viewports = br.ReadBL();
        if (num_viewports < 0 || num_viewports > 4096) bad = true;
    }
    obj->SetNumViewports(num_viewports);
    if (bad) return nullptr;

    const std::int64_t stop = br.BitPosition();
    obj->SetClosed(r2007_plus ? (string_stream_start >= 0 && stop == string_stream_start)
                              : stop == data_anchor_bits);
    if (!obj->Closed()) return obj;
    obj->SetPrinterCfgFile(std::move(printer));
    obj->SetPaperSize(std::move(paper));
    obj->SetCanonicalMediaName(std::move(media));
    obj->SetStylesheet(std::move(stylesheet));
    obj->SetLayoutName(std::move(layout_name));

    struct TailSlot {
        int code;
        const char* name;
    };
    static constexpr std::array<TailSlot, 4> kPreR2004{{
        {4, "block_header"}, {4, "active_viewport"}, {5, "base_ucs"}, {5, "named_ucs"},
    }};
    static constexpr std::array<TailSlot, 5> kR2004{{
        {5, "plotview"}, {4, "block_header"}, {4, "active_viewport"}, {5, "base_ucs"},
        {5, "named_ucs"},
    }};
    static constexpr std::array<TailSlot, 6> kR2007{{
        {5, "plotview"}, {4, "shadeplot"}, {4, "block_header"}, {4, "active_viewport"},
        {5, "base_ucs"}, {5, "named_ucs"},
    }};

    io::BitReader hb(br.Data());
    hb.SeekBits(data_anchor_bits);
    (void)hb.ReadHandle();
    for (std::int64_t i = 0; i < num_reactors; ++i) (void)hb.ReadHandle();

    if (is_r2000 || !xdic_missing) (void)hb.ReadHandle();
    bool tail_ok = true;
    std::vector<std::uint64_t> tail_refs;
    std::uint64_t block_header_ref = 0;
    auto walk_slot = [&](int code, const char* name) {
        const auto h = hb.ReadHandle();
        if (h.code != code) tail_ok = false;
        const auto resolved = h.Resolve(handle);
        tail_refs.push_back(resolved);
        if (std::string_view(name) == "block_header") block_header_ref = resolved;
    };
    if (is_r2000) {
        for (const auto& s : kPreR2004) walk_slot(s.code, s.name);
    } else if (version == DwgVersion::kAc1018) {
        for (const auto& s : kR2004) walk_slot(s.code, s.name);
    } else {
        for (const auto& s : kR2007) walk_slot(s.code, s.name);
    }
    if (num_viewports > 0) {
        for (std::int64_t i = 0; i < num_viewports && tail_ok; ++i) walk_slot(4, "viewport");
    }
    if (tail_ok && hb.BitPosition() <= frame_end_bits && frame_end_bits - hb.BitPosition() < 8) {
        obj->SetTailRefs(std::move(tail_refs));
        obj->SetBlockHeaderRef(block_header_ref);
    }
    return obj;
}

std::unique_ptr<Entity> WalkVportRecord(io::BitReader& br, const DwgVersion version,
                                        const std::uint64_t handle,
                                        const std::int64_t data_anchor_bits,
                                        const std::int64_t frame_end_bits,
                                        const std::int64_t string_stream_start) {
    auto obj = std::make_unique<VportRecordObject>(handle, kVportTypeCode);
    const bool is_r2000 = version == DwgVersion::kAc1015;
    const bool r2007_plus = IsR2007Plus(version);

    (void)br.ReadHandle();
    if (!SkipEed(br)) return nullptr;
    const std::int64_t num_reactors = br.ReadBL();
    if (num_reactors < 0 || num_reactors > 100'000) return nullptr;
    if (!is_r2000) (void)br.ReadB();
    if (version >= DwgVersion::kAc1027) (void)br.ReadB();

    const std::string name = br.ReadTV();
    if (r2007_plus ? name.empty() : false) return nullptr;
    obj->SetName(name);

    const std::int64_t xref_start_bit = br.BitPosition();
    if (r2007_plus) {
        obj->SetXrefResolved(br.ReadBS());
        obj->SetXrefRef(true);
        obj->SetXrefDep(obj->XrefResolved() == 256);
    } else {
        obj->SetXrefRef(br.ReadB());
        obj->SetXrefResolved(br.ReadBS());
        obj->SetXrefDep(br.ReadB());
    }
    if (obj->XrefResolved() != 0 && obj->XrefResolved() != 256) return nullptr;

    bool bad = false;
    auto bd = [&]() {
        const double v = br.ReadBD();
        if (std::isnan(v)) bad = true;
        return v;
    };
    auto rd = [&]() {
        const double v = br.ReadRD();
        if (std::isnan(v)) bad = true;
        return v;
    };
    VportAuxFields aux;
    const std::int64_t view_size_bit = br.BitPosition();
    obj->SetViewSize(bd());
    const std::int64_t view_width_bit = br.BitPosition();
    obj->SetViewWidth(bd());
    obj->SetAspectRatio(obj->ViewSize() == 0 ? 0 : obj->ViewWidth() / obj->ViewSize());
    const std::int64_t view_center_bit = br.BitPosition();
    const double view_cx = rd(), view_cy = rd();
    obj->SetViewCenter(view_cx, view_cy);
    obj->SetViewFitAnchors(view_size_bit, view_width_bit, view_center_bit);
    aux.view_target = {bd(), bd(), bd()};
    aux.view_direction = {bd(), bd(), bd()};
    obj->SetViewTwist(bd());
    obj->SetLensLength(bd());
    obj->SetFrontClipZ(bd());
    obj->SetBackClipZ(bd());
    obj->SetViewMode(static_cast<std::int32_t>(br.ReadBits(4)));
    obj->SetRenderMode(br.ReadRC());
    const std::int64_t lights_anchor_bit = br.BitPosition();
    if (r2007_plus) {
        aux.use_default_lights = br.ReadB();
        aux.default_lighting_type = br.ReadRC();
        aux.brightness = bd();
        aux.contrast = bd();
        aux.ambient_color_index = br.ReadBS();
        aux.ambient_color_rgb = br.ReadBL();
        aux.ambient_color_flag = br.ReadRC();
        if (aux.ambient_color_flag != 0) return nullptr;
        obj->SetHasR2007aFields(true);
    }
    aux.lower_left = {rd(), rd()};
    aux.upper_right = {rd(), rd()};
    aux.ucs_follow = br.ReadB();
    obj->SetCircleZoom(br.ReadBS());
    aux.fast_zoom = br.ReadB();
    aux.ucs_icon = br.ReadBB();
    aux.grid_mode = br.ReadB();
    aux.grid_unit = {rd(), rd()};
    aux.snap_mode = br.ReadB();
    aux.snap_style = br.ReadB();
    aux.snap_isopair = br.ReadBS();
    aux.snap_angle = bd();
    aux.snap_base = {rd(), rd()};
    aux.snap_unit = {rd(), rd()};
    aux.ucs_at_origin = br.ReadB();
    aux.ucs_vp = br.ReadB();
    aux.ucs_origin = {bd(), bd(), bd()};
    aux.ucs_x_dir = {bd(), bd(), bd()};
    aux.ucs_y_dir = {bd(), bd(), bd()};
    aux.ucs_elevation = bd();
    aux.ucs_ortho_view = br.ReadBS();
    if (r2007_plus) {
        obj->SetGridFlags(br.ReadBS());
        obj->SetGridMajor(br.ReadBS());
    }
    if (bad) return nullptr;
    obj->SetAuxFields(std::move(aux));

    const std::int64_t stop = br.BitPosition();
    obj->SetClosed(r2007_plus ? (string_stream_start >= 0 && stop == string_stream_start)
                              : stop == data_anchor_bits);
    if (obj->Closed() && !r2007_plus) {
        obj->SetXrefStartBit(xref_start_bit);
        obj->SetLightsAnchorBit(lights_anchor_bit);

        obj->SetVisualStyleHandle(0);
    }
    (void)frame_end_bits;
    return obj;
}

std::unique_ptr<Entity> families::ReadLayoutRecord(io::BitReader& br, const DwgVersion version,
                                                   const std::uint64_t handle,
                                                   const std::int64_t data_anchor_bits,
                                                   const std::int64_t frame_end_bits,
                                                   const std::int64_t string_stream_start) {
    return WalkLayoutRecord(br, version, handle, data_anchor_bits, frame_end_bits,
                            string_stream_start);
}

std::unique_ptr<Entity> families::ReadVportRecord(io::BitReader& br, const DwgVersion version,
                                                  const std::uint64_t handle,
                                                  const std::int64_t data_anchor_bits,
                                                  const std::int64_t frame_end_bits,
                                                  const std::int64_t string_stream_start) {
    return WalkVportRecord(br, version, handle, data_anchor_bits, frame_end_bits,
                           string_stream_start);
}

}
