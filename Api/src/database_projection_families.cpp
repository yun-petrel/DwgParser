#include "database_projection.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <sstream>

#include "dwg/api/dimension_plan.hpp"
#include "dwg/core/model/entities/dimension.hpp"
#include "dwg/core/model/entities/hatch.hpp"
#include "dwg/core/model/entities/hatch_geometry.hpp"
#include "dwg/core/model/entities/insert.hpp"
#include "dwg/core/model/entities/leader.hpp"
#include "dwg/core/model/entities/mleader.hpp"
#include "dwg/core/model/entities/mtext.hpp"
#include "dwg/core/model/entities/spline.hpp"
#include "dwg/core/model/entities/symbol_tables.hpp"
#include "dwg/core/model/entities/table.hpp"
#include "dwg/core/model/entities/text.hpp"
#include "dwg/core/model/entities/tolerance.hpp"
#include "dwg/core/model/entities/viewport.hpp"
#include "dwg/core/model/entities/wipeout.hpp"
#include "dwg/rendering/aci_palette.hpp"

namespace dwg::api {

void EntityInfoBuilder::Visit(const dwg::core::TextBase& v) {

    FillTextStyleHandle(v.StyleHandle());
    const auto p = v.Insertion();
    info_.center = Point{p.x, p.y, v.Elevation()};

    info_.thickness = v.Thickness();
    info_.elevation = v.Elevation();

    info_.extrusion_z = v.ExtrusionZ();
    info_.text = v.Value();
    info_.height = v.Height();
    info_.rotation = v.Rotation();
    info_.text_width_factor = v.WidthFactor();

    info_.oblique_angle = v.ObliqueAngle();

    const auto ap = v.AlignmentPoint();
    info_.alignment_point = Point{ap.x, ap.y, 0.0};

    const std::int16_t hm = v.HorizMode();
    info_.text_h_align = (hm == 1 || hm == 4) ? 1 : (hm == 2 ? 2 : 0);
    info_.text_v_align = hm == 4 ? 2
                              : (v.VertMode() == 1 ? 1
                               : v.VertMode() == 2 ? 2
                               : v.VertMode() == 3 ? 3 : 0);

    info_.horiz_mode = hm;
    info_.vert_mode = v.VertMode();

    info_.text_generation_flags = v.GenerationFlags();
    if (const auto* a = dynamic_cast<const dwg::core::Attrib*>(&v)) {
        info_.attrib_tag = a->Tag();
        info_.attrib_flags = a->Flags();
        info_.attrib_field_length = a->FieldLength();
        info_.attrib_lock_position = a->LockPosition();
        info_.attrib_locked_in_block = a->LockedInBlock();
        info_.attrib_mtext_type = a->MtextType();

    } else if (const auto* d = dynamic_cast<const dwg::core::AttDef*>(&v)) {
        info_.attrib_tag = d->Tag();
        info_.attrib_prompt = d->Prompt();
        info_.attrib_flags = d->Flags();
        info_.attrib_field_length = d->FieldLength();
        info_.attrib_lock_position = d->LockPosition();
        info_.attrib_locked_in_block = d->LockedInBlock();
        info_.attrib_mtext_type = d->MtextType();
        info_.attrib_keep_duplicate = d->KeepDuplicate();
    }

    FillStyleFonts(v.StyleHandle());

}

void EntityInfoBuilder::Visit(const dwg::core::Text& v) {
    FillTextStyleHandle(v.StyleHandle());
    const auto p = v.Insertion();
    info_.text = v.Value();
    info_.center = Point{p.x, p.y, v.Elevation()};
    info_.height = v.Height();
    info_.rotation = v.Rotation();

    info_.text_width_factor = v.WidthFactor();

    info_.thickness = v.Thickness();
    info_.elevation = v.Elevation();

    info_.extrusion_z = v.ExtrusionZ();

    const auto ap = v.AlignmentPoint();
    info_.alignment_point = Point{ap.x, ap.y, 0.0};

    const std::int16_t hm = v.HorizMode();
    info_.text_h_align = (hm == 1 || hm == 4) ? 1 : (hm == 2 ? 2 : 0);
    info_.text_v_align = hm == 4 ? 2
                              : (v.VertMode() == 1 ? 1
                               : v.VertMode() == 2 ? 2
                               : v.VertMode() == 3 ? 3 : 0);

    info_.horiz_mode = hm;
    info_.vert_mode = v.VertMode();
    info_.text_generation_flags = v.GenerationFlags();
    info_.oblique_angle = v.ObliqueAngle();
    FillStyleFonts(v.StyleHandle());
}

void EntityInfoBuilder::Visit(const dwg::core::MText& v) {
    FillTextStyleHandle(v.StyleHandle());
    const auto p = v.Insertion();
    info_.text = v.Value();
    info_.center = Point{p.x, p.y, p.z};
    info_.height = v.Height();
    info_.width = v.RectWidth();

    const int att = v.Attachment() >= 1 && v.Attachment() <= 9 ? v.Attachment() : 1;
    info_.text_h_align = static_cast<std::uint8_t>((att - 1) % 3);
    info_.text_v_align = static_cast<std::uint8_t>(
        ((att - 1) / 3) == 0 ? 3 : (((att - 1) / 3) == 1 ? 2 : 1));
    info_.text_line_gap = v.LineSpacingFactor() > 0.0 ? v.LineSpacingFactor() : 1.0;
    info_.extrusion_z = v.Extrusion().z;

    info_.text_attachment = v.Attachment();
    info_.rect_width = v.RectWidth();
    info_.rect_height = v.RectHeight();
    info_.line_spacing_style = static_cast<double>(v.LineSpacingStyle());
    info_.line_spacing_factor = v.LineSpacingFactor();
    info_.mtext_flow_dir = v.FlowDirection();
    const auto xa = v.XAxisDirection();
    info_.mtext_x_axis_dir = Point{xa.x, xa.y, xa.z};

    info_.rotation = std::atan2(xa.y, xa.x);
    FillStyleFonts(v.StyleHandle());
}

void EntityInfoBuilder::Visit(const dwg::core::MLeader& v) {

    FillTextStyleHandle(v.StyleHandle());
    for (const auto& node : v.Leaders()) {
        for (const auto& line : node.lines) {
            for (const auto& p : line.points) info_.vertices.push_back(Point{p.x, p.y, p.z});
        }
    }
    info_.text = v.ContentText();
    info_.mleader_leader_count = static_cast<std::int64_t>(v.LeaderCount());
    info_.mleader_vertex_count = static_cast<std::int64_t>(info_.vertices.size());
    info_.mleader_scale = v.ContextScale();
    info_.mleader_text_height = v.MTextHeight();
    info_.mleader_arrow_size = v.CtxArrowSize();
    info_.mleader_landing_gap = v.LandingGap();
    info_.mleader_dogleg_length = v.DoglegLength();
    info_.mleader_scale_factor = v.ScaleFactor();
    info_.mleader_has_landing = v.HasLanding();
    info_.mleader_has_dogleg = v.HasDogleg();
    info_.mleader_has_content = v.HasTextContent() || v.HasBlockContent();
    info_.mleader_content_type = v.ContentType();
    info_.mleader_captured = v.Captured();
    info_.mleader_class_version = v.ClassVersion();

    info_.mleader_top_line_weight = v.TopLineWeight();
    info_.mleader_normal_reversed = v.IsNormalReversed();
    info_.mleader_neg_text_dir = v.IsNegTextDir();
    info_.mleader_mtext_line_spacing_factor = v.MTextLineSpacingFactor();
    info_.mleader_mtext_line_spacing_style = v.MTextLineSpacingStyle();
    info_.mleader_mtext_alignment = v.MTextAlignment();
    info_.mleader_mtext_flow = v.MTextFlow();
    info_.mleader_bg_scale = v.MTextBgScale();
    info_.mleader_bg_transparency = v.MTextBgTransparency();
    info_.mleader_is_bg_fill = v.MTextIsBgFill();
    info_.mleader_is_bg_mask_fill = v.MTextIsBgMaskFill();
    info_.mleader_col_type = v.MTextColType();
    info_.mleader_height_auto = v.MTextIsHeightAuto();
    info_.mleader_col_width = v.MTextColWidth();
    info_.mleader_col_gutter = v.MTextColGutter();
    info_.mleader_col_flow_reversed = v.MTextIsColFlowReversed();
    info_.mleader_word_break = v.MTextWordBreak();
    info_.mleader_mtext_unknown_tail_bit = v.MTextUnknownTailBit();
    info_.mleader_block_rotation = v.BlockRotation();
    const auto cn = v.ContentNormal();
    info_.mleader_content_normal = Point{cn.x, cn.y, cn.z};
    const auto cbn = v.ContextBlockNormal();
    info_.mleader_ctx_block_normal = Point{cbn.x, cbn.y, cbn.z};
    const auto cbl = v.ContextBlockLocation();
    info_.mleader_ctx_block_location = Point{cbl.x, cbl.y, cbl.z};
    info_.mleader_ctx_block_transform = v.ContextBlockTransform();
    const auto bp = v.Base();
    info_.mleader_base_point = Point{bp.x, bp.y, bp.z};
    const auto bd = v.BaseDir();
    info_.mleader_base_dir = Point{bd.x, bd.y, bd.z};
    const auto bv = v.BaseVert();
    info_.mleader_base_vert = Point{bv.x, bv.y, bv.z};
    const auto cb = v.ContentBase();
    info_.mleader_content_base = Point{cb.x, cb.y, cb.z};
    const auto cdir = v.ContentDirection();
    info_.mleader_content_direction = Point{cdir.x, cdir.y, cdir.z};
    info_.mleader_content_width = v.ContentWidth();
    info_.mleader_content_height = v.ContentHeight();
    const auto bs = v.BlockScale();
    info_.mleader_block_scale = Point{bs.x, bs.y, bs.z};
    const auto cbs = v.ContextBlockScale();
    info_.mleader_ctx_block_scale = Point{cbs.x, cbs.y, cbs.z};
    info_.mleader_override_flags = v.OverrideFlags();
    info_.mleader_type_bs = v.TypeBS();
    info_.mleader_style_attachment = v.StyleAttachment();
    info_.mleader_is_annotative = v.IsAnnotative();
    info_.mleader_has_text_frame = v.HasTextFrame();
    info_.mleader_ipe_alignment = v.IpeAlignment();
    info_.mleader_justification = v.Justification();
    info_.mleader_attach_top = v.AttachTop();
    info_.mleader_attach_bottom = v.AttachBottom();
    info_.mleader_is_text_extended = v.IsTextExtended();
    info_.mleader_content_style_handle_json = v.ContentStyleHandle();
    info_.mleader_ctx_text_left = v.CtxTextLeft();
    info_.mleader_ctx_text_right = v.CtxTextRight();
    info_.mleader_ctx_text_angle_type = v.CtxTextAngleType();
    info_.mleader_ctx_text_top = v.CtxTextTop();
    info_.mleader_ctx_text_bottom = v.CtxTextBottom();
    info_.mleader_ctx_text_alignment = v.CtxTextAlignment();
    info_.mleader_text_left = v.TextLeft();
    info_.mleader_text_right = v.TextRight();
    info_.mleader_text_angle_type = v.TextAngleType();

    const auto conv_color = [](const std::optional<dwg::core::MLeaderColor>& c)
        -> std::optional<EntityInfo::MLeaderColorInfo> {
        if (!c.has_value()) return std::nullopt;
        EntityInfo::MLeaderColorInfo out;
        out.index = c->index;
        out.rgb = c->rgb;
        out.name = c->name;
        out.book_name = c->book_name;
        return out;
    };
    info_.mleader_top_line_color = conv_color(v.TopLineColor());
    info_.mleader_top_text_color = conv_color(v.TopTextColor());
    info_.mleader_top_block_color = conv_color(v.TopBlockColor());
    info_.mleader_context_text_color = conv_color(v.ContextTextColor());
    info_.mleader_context_background_color = conv_color(v.ContextBackgroundColor());
    info_.mleader_context_block_color = conv_color(v.ContextBlockColor());
    FillStyleFonts(v.StyleHandle());

    const auto resolve_arrow = [&](const dwg::core::MLeaderLine& line) {
        if (line.has_arrow_size && (line.flags & 0x10) != 0 && line.arrow_size > 0.0)
            return line.arrow_size;
        if ((v.OverrideFlags() & 0x200) != 0 && v.CtxArrowSize() > 0.0)
            return v.CtxArrowSize();
        const double ctx = v.CtxArrowSize();
        const double top = v.TopArrowSize();
        const bool ctx_ok = std::isfinite(ctx) && ctx > 0.0;
        const bool top_ok = std::isfinite(top) && top > 0.0;
        if (ctx_ok || top_ok) return ctx_ok && top_ok ? std::max(ctx, top) : (ctx_ok ? ctx : top);
        const auto it = mleader_style_arrows_.find(v.MLeaderStyleHandle());
        return it != mleader_style_arrows_.end() ? it->second : 0.0;
    };
    for (const auto& node : v.Leaders()) {
        EntityInfo::MLeaderNode out;
        for (const auto& line : node.lines) {
            EntityInfo::MLeaderLeaderLine lo;
            lo.points.reserve(line.points.size());
            for (const auto& p : line.points) lo.points.push_back(Point{p.x, p.y, p.z});
            lo.arrow_size = resolve_arrow(line);

            lo.ltype_handle = line.ltype_handle;
            if (line.ltype_handle != 0) {
                const auto lt = ltypes_.find(line.ltype_handle);
                if (lt != ltypes_.end()) lo.ltype_name = lt->second->Name();
            }

            lo.arrow_handle = line.arrow_handle;
            if (line.arrow_handle != 0) {
                const auto bn = block_names_.find(line.arrow_handle);
                if (bn != block_names_.end()) lo.arrow_name = bn->second;
            }
            out.lines.push_back(std::move(lo));
        }
        out.has_landing = node.has_last_leader_line_point;
        out.has_dogleg = node.has_dogleg;
        out.dogleg_from = Point{node.last_leader_line_point.x, node.last_leader_line_point.y,
                                node.last_leader_line_point.z};
        out.dogleg_vector = Point{node.dogleg_vector.x, node.dogleg_vector.y, node.dogleg_vector.z};
        out.dogleg_length = node.dogleg_length;
        info_.mleader_nodes.push_back(std::move(out));
    }

    if (info_.mleader_nodes.empty()) {
        for (const auto& p : v.LeaderPoints()) info_.mleader_flat_points.push_back(Point{p.x, p.y, 0.0});
    }

    const auto& loc = v.ContentLocation();
    const auto& base = v.Base();
    const bool loc_ok = std::isfinite(loc.x) && std::isfinite(loc.y) && (loc.x != 0.0 || loc.y != 0.0);
    const auto& anchor = loc_ok ? loc : base;
    info_.mleader_content_pos = Point{anchor.x, anchor.y, anchor.z};
    info_.mleader_content_location = Point{loc.x, loc.y, loc.z};
    info_.mleader_content_rotation = v.ContentRotation();
    info_.mleader_content_style_handle = v.ContentStyleHandle();
    info_.mleader_style_handle = v.MLeaderStyleHandle();

    info_.mleader_line_type_handle = v.LineLtypeHandle();
    if (info_.mleader_line_type_handle != 0) {
        const auto lt = ltypes_.find(info_.mleader_line_type_handle);
        if (lt != ltypes_.end()) info_.mleader_line_type_name = lt->second->Name();
    }
    const auto sit = mleader_style_arrows_.find(v.MLeaderStyleHandle());
    info_.mleader_style_arrow_size = sit != mleader_style_arrows_.end() ? sit->second : 0.0;

    FillStyleFontsInto(v.ContentStyleHandle(), info_.mleader_content_font_file,
                       info_.mleader_content_bigfont_file);
}

void EntityInfoBuilder::Visit(const dwg::core::Leader& v) {

    info_.dim_style_handle = v.StyleHandle();

    if (const auto ds = dim_styles_.find(v.StyleHandle());
        ds != dim_styles_.end() && v.StyleHandle() != 0) {
        const auto& d = ds->second->Data();
        const double scale = d.dimscale > 0.0 ? d.dimscale : 1.0;
        info_.dim_style_resolved = true;
        info_.dim_asz = d.dimasz * scale;
    }
    for (const auto& p : v.Points()) info_.vertices.push_back(Point{p.x, p.y, p.z});
    info_.extrusion_z = v.Extrusion().z;

    info_.leader_annot_type = v.AnnotType();
    info_.leader_path_type = v.PathType();
    info_.leader_box_height = v.BoxHeight();
    info_.leader_box_width = v.BoxWidth();
    const auto lo = v.Origin();
    info_.leader_origin = Point{lo.x, lo.y, lo.z};
    const auto le = v.Extrusion();
    info_.leader_extrusion = Point{le.x, le.y, le.z};
    const auto lx = v.XDirection();
    info_.leader_x_direction = Point{lx.x, lx.y, lx.z};
    const auto lio = v.InsertionOffset();
    info_.leader_insertion_offset = Point{lio.x, lio.y, lio.z};
    const auto lep = v.EndPointProjection();
    info_.leader_end_point_projection = Point{lep.x, lep.y, lep.z};
    info_.leader_hookline_dir = v.HooklineDir();
    info_.leader_arrowhead_on = v.ArrowheadOn();
    info_.leader_arrowhead_type = v.ArrowheadType();
    info_.leader_unknown_bit1 = v.UnknownBit1();
    info_.leader_tail_unknown_bit4 = v.TailUnknownBit4();
    info_.leader_tail_unknown_bit5 = v.TailUnknownBit5();
}

void EntityInfoBuilder::Visit(const dwg::core::Tolerance& v) {

    info_.dim_style_handle = v.StyleHandle();
    info_.center = Point{v.Insertion().x, v.Insertion().y, v.Elevation()};
    info_.text = v.Content();

    info_.rotation = 0.0;

    info_.elevation = v.Elevation();

    const auto td = v.Direction();
    info_.tol_dir_x = td.x;
    info_.tol_dir_y = td.y;
    info_.tol_dir_z = td.z;

    std::uint64_t style = v.StyleHandle();
    if (style == 0 || dim_styles_.find(style) == dim_styles_.end()) {
        for (const auto& [h, rec] : dim_styles_) {
            const std::string& name = rec->Data().name;
            if (name.size() == 8 &&
                std::equal(name.begin(), name.end(), "Standard",
                           [](char a, char b) {
                               return std::tolower(static_cast<unsigned char>(a)) ==
                                      std::tolower(static_cast<unsigned char>(b));
                           })) {
                style = h;
                break;
            }
        }
    }
    if (style != 0) {
        if (const auto ds = dim_styles_.find(style); ds != dim_styles_.end()) {
            const auto& d = ds->second->Data();
            const double scale = d.dimscale > 0.0 ? d.dimscale : 1.0;
            info_.dim_style_resolved = true;
            if (d.dimtxt > 0.0) info_.dim_text_height = d.dimtxt * scale;
            info_.dim_gap = d.dimgap * scale;
        }
    }
}

void EntityInfoBuilder::Visit(const dwg::core::DimensionBase& v) {

    info_.dim_style_handle = v.StyleHandle();
    info_.dim_block_handle = v.DimBlockHandle();

    for (const auto& [code, h] : v.DimStyleHandleOverrides()) {
        if (code == 340 && h != 0) {
            info_.dim_text_style_handle = h;
            if (const auto sit = styles_.find(h); sit != styles_.end())
                info_.dim_text_style_name = sit->second->Name();
            break;
        }
    }

    info_.elevation = v.Elevation();
    info_.extrusion_z = v.Extrusion().z;
    double scale = 1.0;
    double dimtxt = 0.0;
    bool has_style = false;

    const DimensionDisplayParams display_defaults;
    double dimrnd = display_defaults.dim_rnd;
    int dimdec = display_defaults.dim_dec;
    int dimzin = display_defaults.dim_zin;
    int dimadec = display_defaults.dim_adec;
    int dimazin = display_defaults.dim_azin;
    int dimaunit = display_defaults.dim_aunit;
    bool tail_decoded = display_defaults.tail_decoded;
    std::string dimpost = display_defaults.dim_post;
    if (const auto ds = dim_styles_.find(v.StyleHandle());
        ds != dim_styles_.end() && v.StyleHandle() != 0) {
        has_style = true;
        const auto& d = ds->second->Data();
        scale = d.dimscale > 0.0 ? d.dimscale : 1.0;
        dimtxt = d.dimtxt;
        dimrnd = d.dimrnd;
        dimdec = d.dimdec;
        dimzin = d.dimzin;
        dimadec = d.dimadec;
        dimazin = d.dimazin;
        dimaunit = d.dimaunit;
        dimpost = d.dimpost;
        tail_decoded = ds->second->Closed();

        info_.dim_style_resolved = true;
        info_.dim_asz = d.dimasz * scale;
        info_.dim_exo = d.dimexo * scale;
        info_.dim_exe = d.dimexe * scale;
        info_.dim_gap = d.dimgap * scale;

        info_.dimclrd = d.dimclrd;
        info_.dimclre = d.dimclre;
        info_.dimclrt = d.dimclrt;
    }

    auto override_of = [&](std::int16_t code, double& out) {
        for (const auto& [c, value] : v.DimStyleOverrides()) {
            if (c == code) {
                out = value;
                return true;
            }
        }
        return false;
    };
    for (const auto& [code, value] : v.DimStyleOverrides()) {
        if (code == 176) info_.dimclrd = static_cast<std::int32_t>(value);
        else if (code == 177) info_.dimclre = static_cast<std::int32_t>(value);
        else if (code == 178) info_.dimclrt = static_cast<std::int32_t>(value);
    }
    double ov_value = 0.0;
    double dimtxt_override = 0.0;
    bool has_dimtxt_override = false;
    if (override_of(41, ov_value)) info_.dim_asz = ov_value * scale;
    if (override_of(42, ov_value)) info_.dim_exo = ov_value * scale;
    if (override_of(44, ov_value)) info_.dim_exe = ov_value * scale;
    if (override_of(147, ov_value)) info_.dim_gap = ov_value * scale;
    if (override_of(140, ov_value)) {
        dimtxt_override = ov_value;
        has_dimtxt_override = true;
    }
    if (has_dimtxt_override && dimtxt_override > 0.0) {
        info_.dim_text_height = dimtxt_override * scale;
    } else if (has_style && dimtxt > 0.0) {
        info_.dim_text_height = dimtxt * scale;
    } else {

        info_.dim_text_height = 2.5;
    }

    info_.dim_subtype = static_cast<std::int16_t>(v.Subtype());
    info_.dim_line_rotation = v.DimLineRotation();
    info_.dim_text_rotation = v.TextRotation();

    const auto mid = v.TextMid();
    info_.center = Point{mid.x, mid.y, v.Elevation()};
    for (const auto& p : v.Points())
        info_.vertices.push_back(Point{p.x, p.y, p.z});

    info_.rotation = 0.0;
    info_.measurement = v.Measurement();

    info_.height = 2.5;

    info_.dim_user_text = v.UserText();

    info_.dim_lspace_style = v.LspaceStyle();
    info_.dim_lspace_factor = v.LspaceFactor();
    const auto isc = v.InsScale();
    info_.dim_ins_scale = Point{isc.x, isc.y, isc.z};
    const auto cip = v.CloneInsPt();
    info_.dim_clone_ins_pt = Point{cip.x, cip.y, 0.0};
    info_.dim_text_flags = v.TextFlags();
    info_.text_attachment = v.Attachment();
    info_.dim_text_mid = Point{mid.x, mid.y, 0.0};
    const auto& dpts = v.Points();
    for (const auto& p : dpts) info_.dim_points.push_back(Point{p.x, p.y, 0.0});

    auto at = [&](std::size_t i) {
        return i < dpts.size() ? Point{dpts[i].x, dpts[i].y, 0.0} : Point{};
    };
    switch (v.Subtype()) {
        case dwg::core::DimSubtype::kLinear:
        case dwg::core::DimSubtype::kAligned:
            info_.dim_xline1 = at(0);
            info_.dim_xline2 = at(1);
            info_.dim_def_point = at(2);
            break;
        case dwg::core::DimSubtype::kRadius:
            info_.dim_def_point = at(0);
            if (const auto* r = dynamic_cast<const dwg::core::DimensionRadius*>(&v))
                info_.leader_length = r->LeaderLength();
            break;
        case dwg::core::DimSubtype::kDiameter:
            info_.dim_def_point = at(1);
            if (const auto* d = dynamic_cast<const dwg::core::DimensionDiameter*>(&v))
                info_.leader_length = d->LeaderLength();
            break;
        case dwg::core::DimSubtype::kAng2ln:

            info_.dim_xline1 = at(1);
            info_.dim_xline2 = at(3);
            info_.dim_def_point = at(0);
            break;
        case dwg::core::DimSubtype::kAng3pt:
            info_.dim_xline1 = at(1);
            info_.dim_xline2 = at(2);
            info_.dim_center = at(3);
            break;
        case dwg::core::DimSubtype::kOrdinate:
            info_.dim_def_point = at(0);
            if (const auto* o = dynamic_cast<const dwg::core::DimensionOrdinate*>(&v))
                info_.ordinate_axis_flag = o->OrdinateAxisFlag();
            break;
    }

    switch (v.Subtype()) {
        case dwg::core::DimSubtype::kLinear: info_.dim_subtype_name = "Linear"; break;
        case dwg::core::DimSubtype::kAligned: info_.dim_subtype_name = "Aligned"; break;
        case dwg::core::DimSubtype::kRadius: info_.dim_subtype_name = "Radial"; break;
        case dwg::core::DimSubtype::kDiameter: info_.dim_subtype_name = "Diametric"; break;
        case dwg::core::DimSubtype::kAng3pt: info_.dim_subtype_name = "Ang3pt"; break;
        case dwg::core::DimSubtype::kAng2ln: info_.dim_subtype_name = "Ang2ln"; break;
        case dwg::core::DimSubtype::kOrdinate: info_.dim_subtype_name = "Ordinate"; break;
    }

    if (const auto* lin = dynamic_cast<const dwg::core::DimensionLinear*>(&v)) {
        info_.oblique_angle = lin->ObliqueAngle();
    } else if (const auto* aln = dynamic_cast<const dwg::core::DimensionAligned*>(&v)) {
        info_.oblique_angle = aln->ObliqueAngle();
    }

    DimensionDisplayParams display = display_defaults;
    display.subtype = info_.dim_subtype;
    display.measurement = v.Measurement();
    display.user_text = v.UserText();
    display.dim_rnd = dimrnd;
    display.dim_dec = dimdec;
    display.dim_zin = dimzin;
    display.dim_adec = dimadec;
    display.dim_azin = dimazin;
    display.dim_aunit = dimaunit;
    display.dim_post = dimpost;
    display.tail_decoded = tail_decoded;
    info_.text = ComposeDimensionDisplayText(display);
}

void EntityInfoBuilder::Visit(const dwg::core::Insert& v) {
    const auto p = v.Position();
    info_.center = Point{p.x, p.y, p.z};
    info_.rotation = v.Rotation();
    info_.is_minsert = v.IsMInsert();

    info_.minsert_cols = v.IsMInsert() ? v.NumColumns() : 1;
    info_.minsert_rows = v.IsMInsert() ? v.NumRows() : 1;
    info_.minsert_col_spacing = v.ColumnSpacing();
    info_.minsert_row_spacing = v.RowSpacing();

    info_.block_handle = v.BlockHandle();
    info_.scale_x = v.ScaleX();
    info_.scale_y = v.ScaleY();
    info_.scale_z = v.ScaleZ();
    info_.extrusion_z = v.Extrusion().z;

    const auto bn = block_names_.find(v.BlockHandle());
    if (bn != block_names_.end()) info_.name = bn->second;
    info_.has_attribs = v.HasAttributes();
}

void EntityInfoBuilder::Visit(const dwg::core::Viewport& v) {
    const auto c = v.Center();
    info_.center = Point{c.x, c.y, v.Elevation()};
    info_.width = v.Width();
    info_.height = v.Height();
    info_.elevation = v.Elevation();

    info_.vport_lens_length = v.LensLength();
    info_.vport_circle_zoom = v.CircleZoom();
    info_.vport_grid_major = v.GridMajor();
    const auto sb = v.SnapBase();
    info_.vport_snap_base = Point{sb.x, sb.y, 0.0};
    const auto su = v.SnapUnit();
    info_.vport_snap_unit = Point{su.x, su.y, 0.0};
    const auto gu = v.GridUnit();
    info_.vport_grid_unit = Point{gu.x, gu.y, 0.0};
    info_.vport_num_frozen_layers = v.NumFrozenLayers();
    info_.vport_status_flag = v.StatusFlag();
    info_.vport_style_sheet = v.StyleSheet();
    info_.vport_render_mode = v.RenderMode();
    info_.vport_ucs_at_origin = v.UcsAtOrigin();
    info_.vport_ucs_vp = v.UcsVp();
    const auto uo = v.UcsOrigin();
    info_.vport_ucs_origin = Point{uo.x, uo.y, uo.z};
    const auto ux = v.UcsXDir();
    info_.vport_ucs_x_dir = Point{ux.x, ux.y, ux.z};
    const auto uy = v.UcsYDir();
    info_.vport_ucs_y_dir = Point{uy.x, uy.y, uy.z};
    info_.vport_ucs_elevation = v.UcsElevation();
    info_.vport_ucs_ortho_view = v.UcsOrthoView();
    info_.vport_shade_plot_mode = v.ShadePlotMode();
    const auto vc = v.ViewCenter();
    info_.vport_view_center = Point{vc.x, vc.y, 0.0};
    info_.vport_twist = v.Twist();
    info_.vport_snap_angle = v.SnapAngle();
    const auto vt = v.ViewTarget();
    info_.vport_view_target = Point{vt.x, vt.y, v.ViewTargetZ()};
    const auto vd = v.ViewDirection();
    info_.vport_view_direction = Point{vd.x, vd.y, v.ViewDirectionZ()};
    info_.vport_front_clip_z = v.FrontClipZ();
    info_.vport_back_clip_z = v.BackClipZ();
    info_.vport_view_size = v.ViewSize();

    info_.vport_has_lighting = v.HasLighting();
    info_.vport_use_default_lights = v.UseDefaultLights();
    info_.vport_default_lighting_type = v.DefaultLightingType();
    info_.vport_brightness = v.Brightness();
    info_.vport_contrast = v.Contrast();
    info_.vport_ambient_color_index = v.AmbientColorIndex();
    info_.vport_ambient_name = v.AmbientName();
    info_.vport_ambient_book = v.AmbientBook();
}

void EntityInfoBuilder::Visit(const dwg::core::Hatch& v) {

    const auto pts = v.BoundaryPoints();
    for (const auto& p : pts)
        info_.vertices.push_back(Point{p.x, p.y, v.Elevation()});
    if (!pts.empty()) info_.center = Point{pts.front().x, pts.front().y, v.Elevation()};
    info_.text = v.PatternName();
    info_.solid_fill = v.SolidFill();
    info_.closed = v.SolidFill();
    info_.hatch_style = v.Style();
    info_.hatch_pattern_type = v.PatternType();
    info_.hatch_path_count = static_cast<std::uint32_t>(v.PathCount());
    info_.hatch_associative = v.IsAssociative();
    info_.hatch_gradient = v.IsGradientFill();

    info_.hatch_gradient_angle = v.GradientAngle();
    info_.hatch_gradient_shift = v.GradientShift();
    info_.hatch_gradient_single_color = v.GradientSingleColor();
    info_.hatch_gradient_tint = v.GradientTint();

    {
        const auto& cols = v.GradientColors();
        const auto resolve = [](const dwg::core::HatchGradientStop& s) {
            if (s.rgb != 0) return s.rgb & 0xFFFFFFu;
            if (s.aci_index >= 1 && s.aci_index <= 255)
                return dwg::rendering::AciRgb(static_cast<std::uint16_t>(s.aci_index));
            return 0u;
        };
        if (!cols.empty()) {
            std::uint32_t c0 = resolve(cols.front());
            std::uint32_t c1 = cols.size() > 1 ? resolve(cols.back()) : c0;
            double s0 = cols.front().shift;
            double s1 = cols.size() > 1 ? cols.back().shift : 1.0;
            if (v.GradientSingleColor()) {
                const double t = std::clamp(v.GradientTint(), -1.0, 1.0);
                const std::uint32_t other = t >= 0 ? 0xFFFFFFu : 0x000000u;
                const double k = std::abs(t);
                const auto mix = [k](std::uint32_t a, std::uint32_t b) {
                    std::uint32_t out = 0;
                    for (int sh = 0; sh < 24; sh += 8) {
                        const double ca = static_cast<double>((a >> sh) & 0xFFu);
                        const double cb = static_cast<double>((b >> sh) & 0xFFu);
                        out |= static_cast<std::uint32_t>(std::lround(ca + (cb - ca) * k))
                               << sh;
                    }
                    return out;
                };
                c1 = mix(c0, other);
            }
            info_.hatch_gradient_stops = {{s0, c0}, {s1, c1}};
        }
    }
    for (const auto& path : v.Paths()) {
        info_.hatch_path_flags.push_back(static_cast<std::int32_t>(path.flag));
        for (const auto& seg : path.segments) {
            if (seg.curve_type == 4)
                info_.hatch_splines.push_back({seg.degree, seg.rational, false});
        }
    }
    if (!v.SolidFill()) {
        info_.hatch_pattern_angle = v.PatternAngle();
        info_.hatch_pattern_scale = v.PatternScale();
        info_.hatch_pattern_double = v.PatternDouble();
    }
    for (const auto& ln : v.PatternLines()) {
        EntityInfo::HatchPatternLineInfo out;
        out.angle = ln.angle;
        out.base_point = Point{ln.base_point.x, ln.base_point.y, 0.0};
        out.offset = Point{ln.offset.x, ln.offset.y, 0.0};
        out.dashes = ln.dashes;
        info_.hatch_pattern_lines.push_back(std::move(out));
    }
    if (v.HasPixelSize()) info_.hatch_pixel_size = v.PixelSize();
    for (const auto& s : v.SeedPoints()) info_.hatch_seed_points.push_back(Point{s.x, s.y, 0.0});

    const auto rings = dwg::core::HatchBoundaryRings(v);
    info_.hatch_rings.reserve(rings.size());
    for (const auto& ring : rings) {
        std::vector<Point> out;
        out.reserve(ring.size());
        for (const auto& p : ring) out.push_back(Point{p.x, p.y, v.Elevation()});
        info_.hatch_rings.push_back(std::move(out));
    }
    const auto segs = dwg::core::HatchPatternSegments(v);
    info_.hatch_pattern_segments.reserve(segs.size());
    for (const auto& [a, b] : segs)
        info_.hatch_pattern_segments.emplace_back(Point{a.x, a.y, v.Elevation()},
                                                  Point{b.x, b.y, v.Elevation()});

    info_.elevation = v.Elevation();
    info_.extrusion_z = v.Extrusion().z;
}

void EntityInfoBuilder::Visit(const dwg::core::Table& v) {

    info_.text = v.TableName();
    info_.center = Point{v.Position().x, v.Position().y, v.Elevation()};
    info_.elevation = v.Elevation();
    info_.rotation = v.Rotation();
    info_.table_style_handle = v.TableStyleHandle();
    info_.table_block_header_handle = v.BlockHeaderHandle();
    info_.table_cell_count = static_cast<std::uint32_t>(v.Cells().size());
    info_.table_columns = static_cast<std::int32_t>(v.Columns());
    info_.table_rows = static_cast<std::int32_t>(v.Rows());
    info_.table_col_widths = v.ColWidths();
    info_.table_row_heights = v.RowHeights();

    info_.table_flag = v.TableFlag();
    const auto hd = v.HorizDirection();
    info_.table_horiz_direction = Point{hd.x, hd.y, 0.0};
    info_.table_col_style_ids = v.ColStyleIds();
    info_.table_row_style_ids = v.RowStyleIds();
    info_.table_tail_unknown_bs = v.TailUnknownBs();
    info_.table_head_version_slot = v.HeadVersionSlot();
    for (const auto& mg : v.MergedCells())
        info_.table_merged_cells.push_back({mg.top_row, mg.left_col, mg.bottom_row, mg.right_col});
    for (const auto& br : v.BreakRows())
        info_.table_break_rows.push_back(
            {Point{br.position.x, br.position.y, br.position.z}, br.start, br.end});
    if (!v.BaseCellStyle().margins.empty()) {
        EntityInfo::TableCellStyleInfo bcs;
        bcs.margin_override_flags = v.BaseCellStyle().margin_override_flags;
        bcs.margins = v.BaseCellStyle().margins;
        bcs.has_content_format = v.BaseCellStyle().has_content_format;
        bcs.cell_alignment = v.BaseCellStyle().cell_alignment;
        bcs.text_height = v.BaseCellStyle().text_height;
        info_.table_base_cell_style = std::move(bcs);
    }
    if (v.StyleOverride().has_value()) {

        const auto& so = *v.StyleOverride();
        EntityInfo::TableStyleOverrideInfo dst;
        dst.flag = so.flag;
        dst.has_title_suppressed = so.has_title_suppressed;
        dst.title_suppressed = so.title_suppressed;
        dst.has_flow_direction = so.has_flow_direction;
        dst.flow_direction = so.flow_direction;
        dst.has_horz_cell_margin = so.has_horz_cell_margin;
        dst.horz_cell_margin = so.horz_cell_margin;
        dst.has_vert_cell_margin = so.has_vert_cell_margin;
        dst.vert_cell_margin = so.vert_cell_margin;
        dst.has_title_row_alignment = so.has_title_row_alignment;
        dst.title_row_alignment = so.title_row_alignment;
        dst.has_header_row_alignment = so.has_header_row_alignment;
        dst.header_row_alignment = so.header_row_alignment;
        dst.has_data_row_alignment = so.has_data_row_alignment;
        dst.data_row_alignment = so.data_row_alignment;
        dst.has_title_row_height = so.has_title_row_height;
        dst.title_row_height = so.title_row_height;
        dst.has_header_row_height = so.has_header_row_height;
        dst.header_row_height = so.header_row_height;
        dst.has_data_row_height = so.has_data_row_height;
        dst.data_row_height = so.data_row_height;
        dst.has_title_fill_none = so.has_title_fill_none;
        dst.title_fill_none = so.title_fill_none;
        dst.has_header_fill_none = so.has_header_fill_none;
        dst.header_fill_none = so.header_fill_none;
        dst.has_data_fill_none = so.has_data_fill_none;
        dst.data_fill_none = so.data_fill_none;
        auto cmc = [](const dwg::core::TableCmcColorCapture& c) {
            EntityInfo::TableCmcColorInfo d;
            d.present = c.present;
            d.index = c.index;
            d.rgb = c.rgb;
            d.name = c.name;
            d.book_name = c.book_name;
            return d;
        };
        dst.title_row_color = cmc(so.title_row_color);
        dst.header_row_color = cmc(so.header_row_color);
        dst.data_row_color = cmc(so.data_row_color);
        dst.title_fill_color = cmc(so.title_fill_color);
        dst.header_fill_color = cmc(so.header_fill_color);
        dst.data_fill_color = cmc(so.data_fill_color);
        info_.table_style_override = std::move(dst);
    }
    for (const auto& cell : v.Cells()) {
        EntityInfo::TableCellValue out;
        out.type = cell.type;
        out.text = cell.text;
        out.formatted_value = cell.formatted_value;
        out.tooltip = cell.tooltip;
        out.value_data_type = cell.value_data_type;
        out.value_format_flags = cell.value_format_flags;
        out.value_unit_type = cell.value_unit_type;
        out.edge_flags = cell.edge_flags;
        out.is_merged_value = cell.is_merged_value;
        out.is_auto_fit = cell.is_auto_fit;
        out.merged_width = cell.merged_width;
        out.merged_height = cell.merged_height;
        out.rotation = cell.rotation;
        out.block_scale = cell.block_scale;
        out.has_override = cell.has_override;
        out.cell_flag_override = cell.cell_flag_override;
        out.virtual_edge_flag = cell.virtual_edge_flag;
        out.has_alignment = cell.has_alignment;
        out.alignment = cell.alignment;
        out.has_text_height = cell.has_text_height;
        out.text_height = cell.text_height;
        out.text_style_handle = cell.text_style_handle;
        if (cell.text_style_handle != 0) {
            const auto it = styles_.find(cell.text_style_handle);
            if (it != styles_.end()) out.text_style_name = it->second->Name();
        }
        out.has_bg_fill_none = cell.has_bg_fill_none;
        out.bg_fill_none = cell.bg_fill_none;
        for (int i = 0; i < 8; ++i) {
            out.edge_slots[i].present = cell.edge_slots[i].present;
            out.edge_slots[i].value = cell.edge_slots[i].value;
        }
        for (const auto& item : cell.custom_data) {
            EntityInfo::TableCustomValue ci;
            ci.name = item.name;
            ci.data_type = item.data_type;
            ci.value_flags = item.value_flags;
            ci.long_value = item.long_value;
            ci.double_value = item.double_value;
            ci.text = item.text;
            out.custom_data.push_back(std::move(ci));
        }
        info_.table_cells.push_back(std::move(out));
    }
}

void EntityInfoBuilder::Visit(const dwg::core::Wipeout& v) {

    const auto ip = v.InsertPoint();
    info_.center = Point{ip.x, ip.y, ip.z};
    for (const auto& vertex : v.ClipVertices())
        info_.vertices.push_back(Point{vertex.x, vertex.y, 0.0});
    info_.width = v.ImageWidth();
    info_.height = v.ImageHeight();
    info_.wipeout_display_props = v.DisplayProps();
    info_.wipeout_clip_boundary_type = v.ClipBoundaryType();
    info_.wipeout_clipping = v.Clipping();
    info_.wipeout_brightness = v.Brightness();
    info_.wipeout_contrast = v.Contrast();
    info_.wipeout_fade = v.Fade();
    info_.wipeout_has_inline_handles = v.HasInlineHandles();
    info_.wipeout_degenerate = v.Degenerate();
}

}
