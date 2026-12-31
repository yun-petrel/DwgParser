#include "database_projection.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

#include "dwg/api/dimension_plan.hpp"
#include "dwg/core/model/entities/arc.hpp"
#include "dwg/core/model/entities/circle.hpp"
#include "dwg/core/model/entities/dimension.hpp"
#include "dwg/core/model/entities/ellipse.hpp"
#include "dwg/core/model/entities/face_3d.hpp"
#include "dwg/core/model/entities/hatch.hpp"
#include "dwg/core/model/entities/hatch_geometry.hpp"
#include "dwg/core/model/entities/infinite_line.hpp"
#include "dwg/core/model/entities/insert.hpp"
#include "dwg/core/model/entities/leader.hpp"
#include "dwg/core/model/entities/line.hpp"
#include "dwg/core/model/entities/lw_polyline.hpp"
#include "dwg/core/model/entities/mesh.hpp"
#include "dwg/core/model/entities/mleader.hpp"
#include "dwg/core/model/entities/mline.hpp"
#include "dwg/core/model/entities/modeler_geometry_entity.hpp"
#include "dwg/core/model/entities/mtext.hpp"
#include "dwg/core/model/entities/point.hpp"
#include "dwg/core/model/entities/polyline_2d.hpp"
#include "dwg/core/model/entities/polyline_3d.hpp"
#include "dwg/core/model/entities/solid.hpp"
#include "dwg/core/model/entities/shape.hpp"
#include "dwg/core/model/entities/spline.hpp"
#include "dwg/core/model/entities/symbol_tables.hpp"
#include "dwg/core/model/entities/table.hpp"
#include "dwg/core/model/entities/text.hpp"
#include "dwg/core/model/entities/tolerance.hpp"
#include "dwg/core/model/entities/viewport.hpp"
#include "dwg/core/model/entities/wipeout.hpp"
#include "dwg/rendering/aci_palette.hpp"

namespace dwg::api {

namespace {

std::vector<double> RecordPattern(const dwg::core::LtypeRecordObject& lt) {
    const auto& dashes = lt.Dashes();
    bool any_ink = false;
    for (const auto& d : dashes) {
        if (d.length > 0.0) {
            any_ink = true;
            break;
        }
    }
    if (!any_ink) return {};
    std::vector<double> out;
    out.reserve(dashes.size());
    for (const auto& d : dashes) out.push_back(d.length);
    return out;
}

std::vector<double> ScaledPattern(const std::vector<double>& raw, double entity_scale) {
    if (raw.empty() || entity_scale <= 0.0 || std::abs(entity_scale - 1.0) < 1e-9) return raw;
    std::vector<double> out(raw);
    for (auto& v : out) v *= entity_scale;
    return out;
}

std::vector<double> ResolveDashPattern(const dwg::core::Entity& e, const LtypeIndex& ltypes,
                                       const LayerIndex& layers, double global_scale) {
    const auto& props = e.Properties();
    const std::uint8_t flags = props.LtypeFlags();
    if (flags == 3 && e.LtypeHandle() != 0) {
        if (const auto it = ltypes.find(e.LtypeHandle()); it != ltypes.end())
            return ScaledPattern(RecordPattern(*it->second),
                                 global_scale * props.LinetypeScale());
    }
    if (flags == 1 || flags == 2) return {};
    if (e.LayerHandle() != 0) {
        if (const auto lit = layers.find(e.LayerHandle()); lit != layers.end() &&
                                                          lit->second->LtypeHandle() != 0) {
            if (const auto it = ltypes.find(lit->second->LtypeHandle()); it != ltypes.end())
                return ScaledPattern(RecordPattern(*it->second),
                                     global_scale * props.LinetypeScale());
        }
    }
    return {};
}

}

void TableIndexCollector::Visit(const dwg::core::LayerRecordObject& r) {
    layers_.emplace(r.HandleId(), &r);
}

void TableIndexCollector::Visit(const dwg::core::LtypeRecordObject& r) {
    ltypes_.emplace(r.HandleId(), &r);
}

void TableIndexCollector::Visit(const dwg::core::StyleRecordObject& r) {
    styles_.emplace(r.HandleId(), &r);
}

void TableIndexCollector::Visit(const dwg::core::DimStyleRecordObject& r) {
    dim_styles_.emplace(r.HandleId(), &r);
}

void TableIndexCollector::Visit(const dwg::core::MLineStyleRecordObject& r) {
    mline_styles_.emplace(r.HandleId(), &r);
}

EntityInfo EntityInfoBuilder::Build(const dwg::core::Entity& e) {
    info_ = EntityInfo{};
    info_.handle = e.HandleId();
    info_.type = std::string(e.TypeName());
    info_.owner_handle = e.OwnerHandle();

    if (info_.owner_handle == 0) {
        const std::int32_t em = static_cast<std::int32_t>(e.Properties().EntMode());
        if (em == 2 && model_space_handle_ != 0) info_.owner_handle = model_space_handle_;
        else if (em == 1 && paper_space_handle_ != 0) info_.owner_handle = paper_space_handle_;
    }
    info_.layer_handle = e.LayerHandle();

    info_.material_handle = e.MaterialHandle();

    if (info_.material_handle == 0) {
        if (e.MaterialFlags() == 1 && material_by_block_handle_ != 0)
            info_.material_handle = material_by_block_handle_;
        else if (e.MaterialFlags() == 2 && material_global_handle_ != 0)
            info_.material_handle = material_global_handle_;
    }
    info_.plot_style_handle = e.PlotStyleHandle();
    info_.visual_style_handle = e.VisualStyleHandle();
    for (const auto& link : e.Hyperlinks())
        info_.hyperlinks.push_back(EntityHyperlink{link.url, link.description});
    if (const auto it = layers_.find(info_.layer_handle); it != layers_.end()) {
        info_.layer_name = it->second->Name();
        const std::int32_t aci = it->second->HasColor() ? it->second->Color() : 0;

        info_.layer_color_index =
            (aci >= 1 && aci <= 255) ? static_cast<std::uint16_t>(aci) : 0;

        if (const auto& lw = it->second->LineWeightRaw(); lw.has_value())
            info_.layer_line_weight_raw = static_cast<std::int16_t>(*lw);

        if (const auto lth = it->second->LtypeHandle(); lth != 0) {
            if (const auto lt = ltypes_.find(lth); lt != ltypes_.end())
                info_.layer_linetype_name = lt->second->Name();
        }
    }
    const auto& props = e.Properties();
    info_.color_index = props.ColorIndex();
    info_.true_color = props.TrueColor();
    info_.has_true_color = props.HasTrueColor();
    info_.linetype_scale = props.LinetypeScale();
    info_.ltype_flags = props.LtypeFlags();

    info_.linetype_handle = (props.LtypeFlags() == 3) ? e.LtypeHandle() : 0;

    if (props.LtypeFlags() == 1) {
        info_.linetype_name = "ByBlock";
    } else if (props.LtypeFlags() == 2) {
        info_.linetype_name = "Continuous";
    } else if (props.LtypeFlags() == 3 && e.LtypeHandle() != 0) {
        if (const auto lt = ltypes_.find(e.LtypeHandle()); lt != ltypes_.end())
            info_.linetype_name = lt->second->Name();
    }

    info_.dash_pattern = ResolveDashPattern(e, ltypes_, layers_, global_scale_);
    info_.line_weight_raw = props.LineWeightRaw();
    info_.ent_mode = props.EntMode();
    info_.invisible = props.Invisible();

    e.Accept(*this);

    const auto text_style_name = [this](std::uint64_t h) -> std::string {
        if (h == 0) return {};
        const auto it = styles_.find(h);
        return it != styles_.end() ? it->second->Name() : std::string{};
    };
    const auto dim_style_name = [this](std::uint64_t h) -> std::string {
        if (h == 0) return {};
        const auto it = dim_styles_.find(h);
        return it != dim_styles_.end() ? it->second->Data().name : std::string{};
    };
    const auto mline_style_name = [this](std::uint64_t h) -> std::string {
        if (h == 0) return {};
        const auto it = mline_styles_.find(h);
        return it != mline_styles_.end() ? it->second->Name() : std::string{};
    };
    const auto named = [](const StyleNameMap& index, std::uint64_t h) -> std::string {
        if (h == 0) return {};
        const auto it = index.find(h);
        return it != index.end() ? it->second : std::string{};
    };
    info_.text_style_name = text_style_name(info_.text_style_handle);
    const std::uint64_t content_style_handle = info_.mleader_content_style_handle != 0
                                                   ? info_.mleader_content_style_handle
                                                   : info_.mleader_content_style_handle_json;
    info_.mleader_content_style_name = text_style_name(content_style_handle);
    info_.dim_style_name = dim_style_name(info_.dim_style_handle);
    info_.table_style_name = named(companion_names_.table_styles, info_.table_style_handle);
    info_.mline_style_name = mline_style_name(info_.mline_style_handle);
    info_.mleader_style_name = named(companion_names_.mleader_styles, info_.mleader_style_handle);
    info_.material_name = named(companion_names_.materials, info_.material_handle);
    info_.plot_style_name = named(companion_names_.plot_styles, info_.plot_style_handle);
    info_.visual_style_name = named(companion_names_.visual_styles, info_.visual_style_handle);
    return std::move(info_);
}

void EntityInfoBuilder::FillTextStyleHandle(std::uint64_t style_handle) {
    info_.text_style_handle = style_handle;
}

void EntityInfoBuilder::FillStyleFonts(std::uint64_t style_handle) {
    FillStyleFontsInto(style_handle, info_.style_font_file, info_.style_bigfont_file);
    if (const auto st = styles_.find(style_handle); st != styles_.end()) {
        info_.style_width_factor = st->second->WidthFactor();
        info_.style_oblique_angle = st->second->ObliqueAngle();
    }
}

void EntityInfoBuilder::FillStyleFontsInto(std::uint64_t style_handle, std::string& main_font,
                                           std::string& big_font) {
    if (const auto st = styles_.find(style_handle); st != styles_.end()) {
        main_font = st->second->FontFile();
        big_font = st->second->BigfontFile();
    }
}

void EntityInfoBuilder::Visit(const dwg::core::Shape& v) {

    FillTextStyleHandle(v.StyleHandle());

    FillStyleFonts(v.StyleHandle());
    const auto p = v.Insertion();
    info_.center = Point{p.x, p.y, p.z};
    info_.elevation = p.z;
    info_.shape_id = v.ShapeId();
    info_.height = v.Size();
    info_.rotation = v.Rotation();
    info_.text_width_factor = v.WidthFactor();
    info_.oblique_angle = v.ObliqueAngle();
    info_.thickness = v.Thickness();
    info_.extrusion_z = v.Extrusion().z;
}

void EntityInfoBuilder::Visit(const dwg::core::Line& v) {
    const auto s = v.Start();
    const auto t = v.End();
    info_.start = Point{s.x, s.y, s.z};
    info_.end = Point{t.x, t.y, t.z};

    info_.thickness = v.Thickness();
    info_.extrusion_z = v.Extrusion().z;
    info_.elevation = s.z;
}

void EntityInfoBuilder::Visit(const dwg::core::Circle& v) {
    const auto c = v.Center();
    info_.center = Point{c.x, c.y, c.z};
    info_.radius = v.Radius();

    info_.thickness = v.Thickness();
    info_.extrusion_z = v.Extrusion().z;
    info_.elevation = c.z;
}

void EntityInfoBuilder::Visit(const dwg::core::Arc& v) {
    const auto c = v.Center();
    info_.center = Point{c.x, c.y, c.z};
    info_.radius = v.Radius();
    info_.start_angle = v.StartAngle();
    info_.end_angle = v.EndAngle();

    info_.thickness = v.Thickness();
    info_.extrusion_z = v.Extrusion().z;
    info_.elevation = c.z;
}

void EntityInfoBuilder::Visit(const dwg::core::Ellipse& v) {
    const auto c = v.Center();
    info_.center = Point{c.x, c.y, v.Elevation()};
    const auto m = v.MajorAxis();

    info_.start = Point{m.x, m.y, m.z};
    info_.radius = std::sqrt(m.x * m.x + m.y * m.y + m.z * m.z);
    info_.axis_ratio = v.AxisRatio();

    info_.text_width_factor = v.AxisRatio();
    info_.start_angle = v.StartAngle();
    info_.end_angle = v.EndAngle();

    info_.extrusion_z = v.Extrusion().z;
    info_.elevation = v.Elevation();
}

void EntityInfoBuilder::Visit(const dwg::core::Point& v) {
    const auto p = v.Position();
    info_.center = Point{p.x, p.y, p.z};

    info_.thickness = v.Thickness();
    info_.elevation = p.z;
}

void EntityInfoBuilder::Visit(const dwg::core::LwPolyline& v) {
    info_.closed = v.Closed();
    info_.width = v.ConstantWidth();
    for (const auto& p : v.Points()) info_.vertices.push_back(Point{p.x, p.y, v.Elevation()});
    info_.thickness = v.Thickness();
    info_.elevation = v.Elevation();

    info_.constant_width = v.ConstantWidth();
    info_.pline_gen = v.PlineGen();
    info_.bulges = v.Bulges();
    info_.vertex_start_widths = v.VertexStartWidths();
    info_.vertex_end_widths = v.VertexEndWidths();

    info_.extrusion_z = v.ExtrusionZ();
}

void EntityInfoBuilder::Visit(const dwg::core::Polyline2d& v) {
    info_.closed = v.Closed();
    info_.thickness = v.Thickness();
    info_.elevation = v.Elevation();

    info_.curve_type = v.CurveType();
    info_.pline_start_width = v.StartWidth();
    info_.pline_end_width = v.EndWidth();
    info_.pline_gen = v.PlineGen();

    info_.extrusion_z = v.ExtrusionZ();
}

void EntityInfoBuilder::Visit(const dwg::core::Polyline3d& v) {

    info_.closed = (v.Flag() & 0x01U) != 0;
    info_.curve_type = v.CurveType();
}

void EntityInfoBuilder::Visit(const dwg::core::Vertex2d& v) {
    const auto p = v.Position();
    info_.center = Point{p.x, p.y, p.z};

    info_.bulges = {v.Bulge()};

    info_.vertex_start_widths = {v.StartWidth()};
    info_.vertex_end_widths = {v.EndWidth()};
}

void EntityInfoBuilder::Visit(const dwg::core::Vertex3d& v) {
    const auto p = v.Position();
    info_.center = Point{p.x, p.y, p.z};
}

void EntityInfoBuilder::Visit(const dwg::core::Spline& v) {
    const auto& pts = v.IsNurbsBranch() ? v.ControlPoints() : v.FitPoints();
    for (const auto& p : pts) info_.vertices.push_back(Point{p.x, p.y, p.z});

    info_.spline_scenario = v.Scenario();
    info_.spline_degree = v.Degree();
    info_.spline_nurbs = v.IsNurbsBranch();
    info_.spline_rational = v.Rational();
    info_.spline_closed = v.Closed();
    info_.spline_periodic = v.Periodic();
    info_.spline_knot_param = v.KnotParam();
    if (v.IsNurbsBranch()) {
        info_.spline_knots = v.Knots();
        for (const auto& p : v.ControlPoints()) {
            info_.spline_ctrl_x.push_back(p.x);
            info_.spline_ctrl_y.push_back(p.y);
        }
        info_.spline_weights = v.Weights();
        info_.spline_knot_tol = v.KnotTolerance();
        info_.spline_ctrl_tol = v.ControlTolerance();
    } else {
        for (const auto& p : v.FitPoints()) info_.spline_fit_points.push_back(Point{p.x, p.y, p.z});
        const auto bt = v.BeginTangent();
        info_.spline_begin_tangent = Point{bt.x, bt.y, bt.z};
        const auto et = v.EndTangent();
        info_.spline_end_tangent = Point{et.x, et.y, et.z};
        info_.spline_fit_tol = v.FitTolerance();

        std::vector<dwg::core::Vec3> fit_ctrl;
        std::vector<double> fit_knots;
        if (v.FitCurveControlPoints(&fit_ctrl, &fit_knots)) {
            info_.spline_degree = 3;
            info_.spline_knots = std::move(fit_knots);
            for (const auto& p : fit_ctrl) {
                info_.spline_ctrl_x.push_back(p.x);
                info_.spline_ctrl_y.push_back(p.y);
            }
        }
    }
}

void EntityInfoBuilder::Visit(const dwg::core::MLine& v) {

    for (const auto& p : v.Centerline())
        info_.vertices.push_back(Point{p.x, p.y, v.Elevation()});
    info_.elevation = v.Elevation();
    info_.extrusion_z = v.Extrusion().z;
    info_.mline_scale = v.Scale();
    info_.mline_justification = v.Justification();
    info_.mline_flags = v.Flags();
    info_.mline_line_count = v.LineCount();
    info_.mline_style_handle = v.MLineStyleHandle();
    for (const auto& vt : v.Vertices()) {
        info_.mline_vertex_dirs.push_back(Point{vt.direction.x, vt.direction.y, vt.direction.z});
        info_.mline_vertex_miters.push_back(Point{vt.miter.x, vt.miter.y, vt.miter.z});
        std::vector<std::vector<double>> seg, area;
        seg.reserve(vt.lines.size());
        area.reserve(vt.lines.size());
        for (const auto& l : vt.lines) {
            seg.push_back(l.segment_params);
            area.push_back(l.area_fill_params);
        }
        info_.mline_line_seg_params.push_back(std::move(seg));
        info_.mline_line_area_params.push_back(std::move(area));
    }
}

void EntityInfoBuilder::Visit(const dwg::core::SolidBase& v) {
    for (const auto& c : v.Corners())
        info_.vertices.push_back(Point{c.x, c.y, v.Elevation()});
    info_.center = info_.vertices.empty() ? Point{} : info_.vertices.front();

    info_.thickness = v.Thickness();
    info_.elevation = v.Elevation();
    info_.extrusion_z = v.Extrusion().z;

    for (const auto& c : v.Corners()) info_.corners.push_back(Point{c.x, c.y, 0.0});
}

void EntityInfoBuilder::Visit(const dwg::core::Face3d& v) {
    for (const auto& c : v.Corners()) info_.vertices.push_back(Point{c.x, c.y, c.z});

    for (const auto& c : v.Corners()) {
        info_.corners.push_back(Point{c.x, c.y, 0.0});
        info_.corner_zs.push_back(c.z);
    }
    info_.corner_z_is_zero = v.CornerZIsZero();
    info_.face_invis_flags = v.InvisFlags();
}

void EntityInfoBuilder::Visit(const dwg::core::Mesh& v) {

    const auto& verts = v.Vertices();
    const auto emit = [&](std::uint32_t from, std::uint32_t to) {
        if (from >= verts.size() || to >= verts.size()) return;
        const auto& a = verts[from];
        const auto& b = verts[to];
        info_.vertices.push_back(Point{a.x, a.y, a.z});
        info_.vertices.push_back(Point{b.x, b.y, b.z});
    };
    if (!v.Edges().empty()) {
        for (const auto& e : v.Edges()) emit(e.from, e.to);
        return;
    }
    const auto& fl = v.FaceList();
    for (std::size_t i = 0; i < fl.size();) {
        const std::size_t n = fl[i];
        ++i;
        if (n < 2 || i + n > fl.size()) break;
        for (std::size_t j = 0; j < n; ++j) emit(fl[i + j], fl[i + (j + 1) % n]);
        i += n;
    }
}

void EntityInfoBuilder::Visit(const dwg::core::InfiniteLineBase& v) {

    const auto p = v.Point();
    info_.center = Point{p.x, p.y, p.z};

    const auto d = v.Direction();
    const double len = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    info_.direction = len > 0.0 ? Point{d.x / len, d.y / len, d.z / len} : Point{};
    info_.start = Point{p.x, p.y, p.z};
    info_.end = len > 0.0 ? Point{p.x + d.x / len, p.y + d.y / len, p.z + d.z / len}
                          : info_.start;
}

void EntityInfoBuilder::Visit(const dwg::core::ModelerGeometryEntity& v) {

    if (v.AcisData().has_value()) {
        info_.acis_data_len = static_cast<std::int64_t>(v.AcisData()->size());

        static constexpr char kSolidHistoryMarker[] = "acadSolidHistory";
        const auto& bytes = *v.AcisData();
        info_.acis_has_solid_history =
            std::search(bytes.begin(), bytes.end(), kSolidHistoryMarker,
                        kSolidHistoryMarker + sizeof(kSolidHistoryMarker) - 1) != bytes.end();
    }
    for (const auto& p : v.AcisVertices()) {
        info_.acis_vertices.push_back(Point{p.x, p.y, p.z});

        if (v.AcisVerticesWcs()) info_.vertices.push_back(Point{p.x, p.y, p.z});
    }
    if (!v.AcisEmpty()) info_.acis_unknown_bit = v.AcisUnknownBit();
}

std::optional<TableObjectInfo> TableObjectInfoBuilder::Build(const dwg::core::Entity& obj) {
    info_ = TableObjectInfo{};
    matched_ = false;
    obj.Accept(*this);
    if (!matched_) return std::nullopt;
    return std::move(info_);
}

void TableObjectInfoBuilder::Visit(const dwg::core::SymbolTableControlObject& v) {
    matched_ = true;
    info_.handle = v.HandleId();
    info_.kind = std::string(dwg::core::SymbolTableKindName(v.Kind()));
    info_.type_code = v.DwgTypeCode();
    info_.declared_entries = v.DeclaredEntries();
    info_.entries = v.Entries();
    info_.extra_refs = v.ExtraRefs();
    info_.num_more_handles = v.NumMoreHandles();
    info_.has_strings = v.HasStrings();
    info_.closed = v.Closed();
    info_.entries_closed = v.EntriesClosed();
}

void TableObjectInfoBuilder::Visit(const dwg::core::LayerRecordObject& v) {
    matched_ = true;
    info_.handle = v.HandleId();
    info_.kind = "Layer";
    info_.type_code = v.DwgTypeCode();
    info_.name = v.Name();
    info_.has_color = v.HasColor();
    info_.color = v.Color();

    info_.true_color = v.TrueColor();
    info_.has_true_color = ((info_.true_color >> 24) & 0xFFu) == 0xC2u;
    info_.dxf70 = v.Dxf70();
    info_.frozen = v.Frozen();
    info_.off = v.Off();
    info_.render_visible = v.IsVisible();
    info_.frozen_in_new = v.FrozenInNew();
    info_.locked = v.Locked();
    info_.plot_flag = v.PlotFlag();
    info_.line_weight_raw = v.LineWeightRaw();
    info_.xref_ref = v.XrefRef();
    info_.xref_resolved = v.XrefResolved();
    info_.xref_dep = v.XrefDep();

    info_.layer_ltype_handle = v.LtypeHandle();
    info_.layer_plot_style_handle = v.PlotStyleHandle();
    info_.layer_material_handle = v.MaterialHandle();
    info_.layer_visual_style_handle = v.VisualStyleHandle();
}

void TableObjectInfoBuilder::Visit(const dwg::core::BlockHeaderObject& v) {
    matched_ = true;
    info_.handle = v.HandleId();
    info_.kind = "BlockHeader";
    info_.type_code = v.DwgTypeCode();
    info_.name = v.Name();
    info_.closed = v.Closed();
    info_.anonymous = v.Anonymous();
    info_.owned_resolved = v.OwnedResolved();
    info_.owned = v.OwnedHandles();
    info_.num_inserts = v.NumInserts();
    info_.base_x = v.BasePoint().x;
    info_.base_y = v.BasePoint().y;
    info_.base_z = v.BasePoint().z;
    info_.preview_size = v.PreviewSize();
    info_.description = v.Description();
}

void TableObjectInfoBuilder::Visit(const dwg::core::LtypeRecordObject& v) {
    matched_ = true;
    info_.handle = v.HandleId();
    info_.kind = "Ltype";
    info_.type_code = v.DwgTypeCode();
    info_.name = v.Name();
    info_.closed = v.Closed();
    info_.xref_ref = v.XrefRef();
    info_.xref_resolved = v.XrefResolved();
    info_.xref_dep = v.XrefDep();
    info_.description = v.Description();
    info_.pattern_len = v.PatternLen();
    info_.alignment = v.Alignment();
    info_.num_dashes = v.NumDashes();
    info_.has_text = v.HasText();
    for (const auto& d : v.Dashes()) {
        LinetypeDashInfo di;
        di.length = d.length;
        di.complex_shapecode = d.complex_shapecode;
        di.x_offset = d.x_offset;
        di.y_offset = d.y_offset;
        di.scale = d.scale;
        di.rotation = d.rotation;
        di.shape_flag = d.shape_flag;
        info_.dashes.push_back(di);
    }
}

void TableObjectInfoBuilder::Visit(const dwg::core::StyleRecordObject& v) {
    matched_ = true;
    info_.handle = v.HandleId();
    info_.kind = "Style";
    info_.type_code = v.DwgTypeCode();
    info_.name = v.Name();
    info_.closed = v.Closed();
    info_.xref_ref = v.XrefRef();
    info_.xref_resolved = v.XrefResolved();
    info_.xref_dep = v.XrefDep();
    info_.font_file = v.FontFile();
    info_.bigfont_file = v.BigfontFile();
    info_.is_shape = v.IsShape();
    info_.is_vertical = v.IsVertical();
    info_.fixed_height = v.FixedHeight();
    info_.width_factor = v.WidthFactor();
    info_.oblique_angle = v.ObliqueAngle();
    info_.generation = v.Generation();
    info_.last_height = v.LastHeight();
}

void TableObjectInfoBuilder::Visit(const dwg::core::DimStyleRecordObject& v) {
    matched_ = true;
    info_.handle = v.HandleId();
    info_.kind = "Dimstyle";
    info_.type_code = v.DwgTypeCode();
    info_.name = v.Data().name;
    info_.closed = v.Closed();
    info_.xref_ref = v.Data().xref_ref;
    info_.xref_resolved = v.Data().xref_resolved;
    info_.xref_dep = v.Data().xref_dep;
    const dwg::core::DimStyleData& d = v.Data();
    info_.dimpost = d.dimpost;
    info_.dimapost = d.dimapost;
    info_.dimscale = d.dimscale;
    info_.dimasz = d.dimasz;
    info_.dimexo = d.dimexo;
    info_.dimexe = d.dimexe;
    info_.dimtxt = d.dimtxt;
    info_.dimtsz = d.dimtsz;
    info_.dimgap = d.dimgap;
    info_.dimlfac = d.dimlfac;
    info_.dimtfac = d.dimtfac;
    info_.dimtad = d.dimtad;
    info_.dimjust = d.dimjust;
    info_.dimclrd = d.dimclrd;
    info_.dimclre = d.dimclre;
    info_.dimclrt = d.dimclrt;
    info_.dimlwd = d.dimlwd;
    info_.dimlwe = d.dimlwe;
    info_.dimdec = d.dimdec;
    info_.dimtdec = d.dimtdec;
    info_.dimtol = d.dimtol;
    info_.dimtih = d.dimtih;
    info_.dimtoh = d.dimtoh;
    info_.dimtofl = d.dimtofl;
    info_.dimsah = d.dimsah;
    info_.dimupt = d.dimupt;
    info_.dimfxlon = d.dimfxlon;

    info_.dimdli = d.dimdli;
    info_.dimdle = d.dimdle;
    info_.dimfxl = d.dimfxl;
    info_.dimjogang = d.dimjogang;
    info_.dimtfill = d.dimtfill;
    info_.dimtfillclr = d.dimtfillclr;
    info_.dimse1 = d.dimse1;
    info_.dimse2 = d.dimse2;
    info_.dimsd1 = d.dimsd1;
    info_.dimsd2 = d.dimsd2;
    info_.dimarcsym = d.dimarcsym;
    info_.dimcen = d.dimcen;
    info_.dimtix = d.dimtix;
    info_.dimsoxd = d.dimsoxd;
    info_.dimtvp = d.dimtvp;
    info_.dimatfit = d.dimatfit;
    info_.dimtmove = d.dimtmove;
    info_.dimrnd = d.dimrnd;
    info_.dimlunit = d.dimlunit;
    info_.dimfrac = d.dimfrac;
    info_.dimdsep = d.dimdsep;
    info_.dimadec = d.dimadec;
    info_.dimaunit = d.dimaunit;
    info_.dimzin = d.dimzin;
    info_.dimazin = d.dimazin;
    info_.dimalt = d.dimalt;
    info_.dimaltu = d.dimaltu;
    info_.dimaltd = d.dimaltd;
    info_.dimaltf = d.dimaltf;
    info_.dimaltrnd = d.dimaltrnd;
    info_.dimaltz = d.dimaltz;
    info_.dimalttd = d.dimalttd;
    info_.dimalttz = d.dimalttz;
    info_.dimlim = d.dimlim;
    info_.dimtp = d.dimtp;
    info_.dimtm = d.dimtm;
    info_.dimtolj = d.dimtolj;
    info_.dimtzin = d.dimtzin;
    info_.dimtxtdirection = d.dimtxtdirection;
    info_.dimaltmzf = d.dimaltmzf;
    info_.dimmzf = d.dimmzf;
}

void TableObjectInfoBuilder::Visit(const dwg::core::LayoutRecordObject& v) {
    matched_ = true;
    info_.handle = v.HandleId();
    info_.kind = "Layout";
    info_.type_code = v.DwgTypeCode();
    info_.closed = v.Closed();
    info_.xref_ref = v.XrefRef();
    info_.xref_resolved = v.XrefResolved();
    info_.xref_dep = v.XrefDep();
    info_.printer_cfg_file = v.PrinterCfgFile();
    info_.paper_size = v.PaperSize();
    info_.canonical_media_name = v.CanonicalMediaName();
    info_.stylesheet = v.Stylesheet();
    info_.layout_name = v.LayoutName();
    info_.tab_order = v.TabOrder();
    info_.layout_flags = v.LayoutFlags();
    info_.ext_min_x = v.ExtMin().x;
    info_.ext_min_y = v.ExtMin().y;
    info_.ext_min_z = v.ExtMin().z;
    info_.ext_max_x = v.ExtMax().x;
    info_.ext_max_y = v.ExtMax().y;
    info_.ext_max_z = v.ExtMax().z;
    info_.num_viewports = v.NumViewports();
    info_.layout_tail_refs = v.TailRefs();
}

void TableObjectInfoBuilder::Visit(const dwg::core::VportRecordObject& v) {
    matched_ = true;
    info_.handle = v.HandleId();
    info_.kind = "Vport";
    info_.type_code = v.DwgTypeCode();
    info_.name = v.Name();
    info_.closed = v.Closed();
    info_.xref_ref = v.XrefRef();
    info_.xref_resolved = v.XrefResolved();
    info_.xref_dep = v.XrefDep();
    info_.view_size = v.ViewSize();
    info_.view_width = v.ViewWidth();
    info_.aspect_ratio = v.AspectRatio();
    info_.view_twist = v.ViewTwist();
    info_.lens_length = v.LensLength();
    info_.front_clip_z = v.FrontClipZ();
    info_.back_clip_z = v.BackClipZ();
    info_.view_mode = v.ViewMode();
    info_.render_mode = v.RenderMode();
    info_.circle_zoom = v.CircleZoom();
    info_.grid_flags = v.GridFlags();
    info_.grid_major = v.GridMajor();
    info_.has_r2007a_fields = v.HasR2007aFields();
    info_.xref_start_bit = v.XrefStartBit();
    info_.lights_anchor_bit = v.LightsAnchorBit();
    info_.visual_style_handle = v.VisualStyleHandle();

    const auto& a = v.AuxFields();
    auto& d = info_.vport;
    d.view_center = {v.ViewCenterX(), v.ViewCenterY(), 0.0};
    d.view_target = {a.view_target.x, a.view_target.y, a.view_target.z};
    d.view_direction = {a.view_direction.x, a.view_direction.y, a.view_direction.z};
    d.lower_left = {a.lower_left.x, a.lower_left.y, 0.0};
    d.upper_right = {a.upper_right.x, a.upper_right.y, 0.0};
    d.ucs_follow = a.ucs_follow;
    d.fast_zoom = a.fast_zoom;
    d.ucs_icon = a.ucs_icon;
    d.grid_mode = a.grid_mode;
    d.grid_unit = {a.grid_unit.x, a.grid_unit.y, 0.0};
    d.snap_mode = a.snap_mode;
    d.snap_style = a.snap_style;
    d.snap_isopair = a.snap_isopair;
    d.snap_angle = a.snap_angle;
    d.snap_base = {a.snap_base.x, a.snap_base.y, 0.0};
    d.snap_unit = {a.snap_unit.x, a.snap_unit.y, 0.0};
    d.ucs_at_origin = a.ucs_at_origin;
    d.ucs_vp = a.ucs_vp;
    d.ucs_origin = {a.ucs_origin.x, a.ucs_origin.y, a.ucs_origin.z};
    d.ucs_x_dir = {a.ucs_x_dir.x, a.ucs_x_dir.y, a.ucs_x_dir.z};
    d.ucs_y_dir = {a.ucs_y_dir.x, a.ucs_y_dir.y, a.ucs_y_dir.z};
    d.ucs_elevation = a.ucs_elevation;
    d.ucs_ortho_view = a.ucs_ortho_view;
    d.use_default_lights = a.use_default_lights;
    d.default_lighting_type = a.default_lighting_type;
    d.brightness = a.brightness;
    d.contrast = a.contrast;
    d.ambient_color_index = a.ambient_color_index;
    d.ambient_color_rgb = a.ambient_color_rgb;
    d.ambient_color_flag = a.ambient_color_flag;
}

void TableObjectInfoBuilder::Visit(const dwg::core::AppidRecordObject& v) {
    matched_ = true;
    info_.handle = v.HandleId();
    info_.kind = "Appid";
    info_.type_code = v.DwgTypeCode();
    info_.name = v.Name();
    info_.closed = v.Closed();
    info_.xref_ref = v.XrefRef();
    info_.xref_resolved = v.XrefResolved();
    info_.xref_dep = v.XrefDep();
}

void TableObjectInfoBuilder::Visit(const dwg::core::MLineStyleRecordObject& v) {
    matched_ = true;
    info_.handle = v.HandleId();
    info_.kind = "MlineStyle";
    info_.type_code = v.DwgTypeCode();
    info_.name = v.Name();
    info_.description = v.Description();
    info_.closed = v.Closed();
    info_.mline_flag = v.Flag();
    info_.fill_color_index = v.FillColor().index;
    info_.fill_color_rgb = v.FillColor().rgb;
    info_.fill_color_flag = v.FillColor().flag;
    info_.start_angle = v.StartAngle();
    info_.end_angle = v.EndAngle();
    for (const auto& l : v.Lines()) {
        MLineStyleLineInfo li;
        li.offset = l.offset;
        li.color_index = l.color.index;
        li.color_rgb = l.color.rgb;
        li.color_flag = l.color.flag;
        li.lt_index = l.lt_index;
        li.lt_handle = l.lt_handle;
        info_.mline_lines.push_back(std::move(li));
    }
}

std::optional<BlockHeaderInfo> BlockHeaderInfoBuilder::Build(const dwg::core::Entity& obj) {
    info_ = BlockHeaderInfo{};
    matched_ = false;
    obj.Accept(*this);
    if (!matched_) return std::nullopt;
    return std::move(info_);
}

void BlockHeaderInfoBuilder::Visit(const dwg::core::BlockHeaderObject& v) {
    matched_ = true;
    info_.handle = v.HandleId();
    info_.name = v.Name();
    const auto& bp = v.BasePoint();
    info_.base_x = bp.x;
    info_.base_y = bp.y;
    info_.base_z = bp.z;
    info_.owned = v.OwnedHandles();
    info_.owned_resolved = v.OwnedResolved();
}

}
