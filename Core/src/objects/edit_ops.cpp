#include "dwg/core/objects/edit_ops.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "dwg/core/compat/gbk.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "edit_ops_strings.hpp"
#include "dwg/core/objects/circle_geometry_codec.hpp"
#include "dwg/core/objects/dimension_geometry_codec.hpp"
#include "dwg/core/objects/ellipse_geometry_codec.hpp"
#include "dwg/core/objects/line_geometry_codec.hpp"
#include "dwg/core/objects/lw_polyline_geometry_codec.hpp"
#include "dwg/core/objects/leader_geometry_codec.hpp"
#include "dwg/core/objects/point_geometry_codec.hpp"
#include "dwg/core/objects/solid_geometry_codec.hpp"
#include "dwg/core/objects/spline_hatch_synth.hpp"
#include "dwg/core/objects/tolerance_geometry_codec.hpp"
#include "reader/entity_type_codes.hpp"

namespace dwg::core::objects {
namespace {

using entity_type_codes_internal::kTypeArc;
using entity_type_codes_internal::kTypeAttrib;
using entity_type_codes_internal::kTypeCircle;
using entity_type_codes_internal::kTypeEllipse;
using entity_type_codes_internal::kTypeLine;
using entity_type_codes_internal::kTypeMText;
using entity_type_codes_internal::kTypeLeader;
using entity_type_codes_internal::kTypeLwPolyline;
using entity_type_codes_internal::kTypePoint;
using entity_type_codes_internal::kTypeSeqEnd;
using entity_type_codes_internal::kTypeSolid;
using entity_type_codes_internal::kTypeSpline;
using entity_type_codes_internal::kTypeHatch;
using entity_type_codes_internal::kTypeTolerance;
using entity_type_codes_internal::kTypeText;
using entity_type_codes_internal::kTypeInsert;

constexpr double kRefRectWidth = 13.090303862899901;

void WriteSolidBody(io::BitWriter& w, const EditOp& op) {
    SolidGeometry g;
    g.thickness = 0.0;
    g.elevation = 0.0;
    g.corners[0] = Vec2{op.x1, op.y1};
    g.corners[1] = Vec2{op.x2, op.y2};
    g.corners[2] = Vec2{op.x3, op.y3};
    g.corners[3] = Vec2{op.x4, op.y4};
    g.extrusion = Vec3{0.0, 0.0, 1.0};
    WriteSolidGeometry(w, g);
}

void WriteToleranceBody(io::BitWriter& w, DwgVersion version, const EditOp& op) {
    ToleranceGeometry g;
    g.insertion = Vec3{op.x1, op.y1, 0.0};
    g.direction = Vec3{op.x2, op.y2, 0.0};
    g.normal = Vec3{0.0, 0.0, 1.0};
    if (IsR2007Plus(version)) {

        io::BitWriter sw;
        const std::int64_t cs = sw.BitPosition();
        WriteTuCentral(sw, op.text);
        WriteStringFooter(sw, static_cast<std::uint32_t>(sw.BitPosition() - cs));
        sw.WriteB(true);
        g.tail_bit_len = sw.BitPosition() - cs;
        g.tail_bytes = sw.Take();
    } else {
        const auto bytes = EncodeCodepage(op.text);
        g.content_len = static_cast<std::int16_t>(bytes.size());
        g.content_bytes = bytes;
    }
    WriteToleranceGeometry(w, version, g);
}

void WriteLeaderBody(io::BitWriter& w, DwgVersion version, const EditOp& op) {
    LeaderGeometry g;
    g.unknown_bit1 = false;
    g.annot_type = 0;
    g.path_type = 0;
    g.points.reserve(op.poly_xs.size());
    for (std::size_t i = 0; i < op.poly_xs.size(); ++i) {
        g.points.push_back(Vec3{op.poly_xs[i], op.poly_ys[i], 0.0});
    }
    g.origin = g.points.front();
    g.extrusion = Vec3{0.0, 0.0, 1.0};
    g.x_direction = Vec3{1.0, 0.0, 0.0};
    g.insertion_offset = Vec3{0.0, 0.0, 0.0};
    g.end_point_projection = Vec3{0.0, 0.0, 0.0};
    g.box_height = 0.0;
    g.box_width = 0.0;
    g.hookline_dir = false;
    g.arrowhead_on = op.arrowhead_on;
    g.arrowhead_type = 0;
    WriteLeaderGeometry(w, version, g);
}

void WritePolylineBody(io::BitWriter& w, DwgVersion version, const EditOp& op) {
    LwPolylineGeometry g;
    g.flag = 0;
    if (op.closed) g.flag |= 512;
    if (op.constant_width != 0.0) g.flag |= 4;
    if (!op.bulges.empty()) g.flag |= 16;
    if (!op.start_widths.empty() && !op.end_widths.empty()) g.flag |= 32;
    if (op.elevation != 0.0) g.flag |= 8;
    g.constant_width = op.constant_width;
    g.elevation = op.elevation;
    g.thickness = 0.0;
    g.extrusion = Vec3{0.0, 0.0, 1.0};
    const std::size_t n = op.poly_xs.size();
    g.points.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        g.points.push_back(Vec2{op.poly_xs[i], op.poly_ys[i]});
    }
    g.bulges = op.bulges;
    g.start_widths = op.start_widths;
    g.end_widths = op.end_widths;
    WriteLwPolylineGeometry(w, version, g);
}

void WriteLineBody(io::BitWriter& w, const EditOp& op) {
    LineGeometry g;
    g.start = Vec3{op.x1, op.y1, op.z1};
    g.end = Vec3{op.x2, op.y2, op.z2};
    g.thickness = 0.0;
    g.extrusion = Vec3{0.0, 0.0, 1.0};
    WriteLineGeometry(w, g);
}

void WriteCircleBody(io::BitWriter& w, const EditOp& op) {
    CircleGeometry g;
    g.center = Vec3{op.x1, op.y1, op.z1};
    g.radius = op.radius;
    g.thickness = 0.0;
    g.extrusion = Vec3{0.0, 0.0, 1.0};
    WriteCircleGeometry(w, g);
}

void WriteArcBody(io::BitWriter& w, const EditOp& op) {
    ArcGeometry g;
    g.center = Vec3{op.x1, op.y1, op.z1};
    g.radius = op.radius;
    g.start_angle = op.start_angle;
    g.end_angle = op.end_angle;
    g.thickness = 0.0;
    g.extrusion = Vec3{0.0, 0.0, 1.0};
    WriteArcGeometry(w, g);
}

void WriteEllipseBody(io::BitWriter& w, const EditOp& op) {
    EllipseGeometry g;
    g.center = Vec3{op.x1, op.y1, op.z1};
    g.major_axis = Vec3{op.x2, op.y2, op.z2};
    g.normal = Vec3{0.0, 0.0, op.mirrored ? -1.0 : 1.0};
    g.axis_ratio = op.axis_ratio;
    g.start_angle = op.start_angle;
    g.end_angle = op.end_angle;
    WriteEllipseGeometry(w, g);
}

void WritePointBody(io::BitWriter& w, const EditOp& op) {
    PointGeometry g;
    g.position = Vec3{op.x1, op.y1, op.z1};
    g.thickness = 0.0;
    g.extrusion = Vec3{0.0, 0.0, 1.0};
    g.x_angle = 0.0;
    WritePointGeometry(w, g);
}

void WriteMTextBody(io::BitWriter& w, DwgVersion version, const EditOp& op) {
    const bool r2007 = IsR2007Plus(version);
    const double rotation = op.rotation;
    w.WriteBD(op.x1); w.WriteBD(op.y1); w.WriteBD(op.z1);
    w.WriteBD(0.0); w.WriteBD(0.0); w.WriteBD(1.0);
    w.WriteBD(std::cos(rotation)); w.WriteBD(std::sin(rotation)); w.WriteBD(0.0);
    w.WriteBD(op.has_rect_width ? op.rect_width : kRefRectWidth);
    if (r2007) w.WriteBD(0.0);
    w.WriteBD(op.height);
    w.WriteBS(op.attachment);
    w.WriteBS(5);
    w.WriteBD(0.0); w.WriteBD(0.0);
    if (!r2007) WriteTvInline(w, op.text);
    w.WriteBS(1);
    w.WriteBD(1.0);
    w.WriteB(false);
    if (version >= DwgVersion::kAc1018) {
        w.WriteB(true);
        w.WriteB(false);
    }
    if (version >= DwgVersion::kAc1032) w.WriteB(false);
    if (r2007) {
        const std::int64_t cs = w.BitPosition();
        WriteTuCentral(w, op.text);
        WriteStringFooter(w, static_cast<std::uint32_t>(w.BitPosition() - cs));
        w.WriteB(true);
    }
}

void WriteTextMain(io::BitWriter& w, DwgVersion version, const EditOp& op) {
    const bool r2007 = IsR2007Plus(version);
    std::uint8_t flags = 0xFF;
    if (op.elevation != 0.0) flags &= 0xFE;
    if (op.has_align) flags &= 0xFD;
    if (op.oblique != 0.0) flags &= 0xFB;
    if (op.rotation != 0.0) flags &= 0xF7;
    if (op.width_factor != 1.0) flags &= 0xEF;
    if (op.halign != 0) flags &= 0xBF;
    if (op.valign != 0) flags &= 0x7F;

    w.WriteRC(flags);
    if ((flags & 0x01) == 0) w.WriteRD(op.elevation);
    w.WriteRD(op.x1);
    w.WriteRD(op.y1);
    if ((flags & 0x02) == 0) {
        w.WriteDD(op.align_x, op.x1);
        w.WriteDD(op.align_y, op.y1);
    }
    w.WriteBE(0.0, 0.0, 1.0);
    w.WriteBT(0.0);
    if ((flags & 0x04) == 0) w.WriteRD(op.oblique);
    if ((flags & 0x08) == 0) w.WriteRD(op.rotation);
    w.WriteRD(op.height);
    if ((flags & 0x10) == 0) w.WriteRD(op.width_factor);
    if (!r2007) WriteTvInline(w, op.text);
    if ((flags & 0x20) == 0) w.WriteBS(0);
    if ((flags & 0x40) == 0) w.WriteBS(op.halign);
    if ((flags & 0x80) == 0) w.WriteBS(op.valign);
}

void WriteTextBody(io::BitWriter& w, DwgVersion version, const EditOp& op) {
    WriteTextMain(w, version, op);
    if (IsR2007Plus(version)) {
        const std::int64_t cs = w.BitPosition();
        WriteTuCentral(w, op.text);
        WriteStringFooter(w, static_cast<std::uint32_t>(w.BitPosition() - cs));
        w.WriteB(true);
    }
}

void WriteAttribBody(io::BitWriter& w, DwgVersion version, const EditOp& op) {
    const bool r2007 = IsR2007Plus(version);
    WriteTextMain(w, version, op);
    if (!r2007) WriteTvInline(w, op.tag);
    if (version >= DwgVersion::kAc1024) w.WriteRC(0);
    if (version >= DwgVersion::kAc1032) w.WriteRC(1);
    w.WriteBS(0);

    w.WriteRC(static_cast<std::uint8_t>(op.attrib_flags));
    if (r2007) {

        w.WriteB(op.attrib_lock_position != 0);
        const std::int64_t cs = w.BitPosition();
        WriteTuCentral(w, op.text);
        WriteTuCentral(w, op.tag);
        WriteStringFooter(w, static_cast<std::uint32_t>(w.BitPosition() - cs));
        w.WriteB(true);
    }
}

bool AllFinite3(double a, double b, double c) {
    return std::isfinite(a) && std::isfinite(b) && std::isfinite(c);
}

void WriteDimensionBody(io::BitWriter& w, DwgVersion version, std::int16_t type_code,
                        const EditOp& op) {
    DimensionGeometry g;
    g.class_version = 0;
    g.extrusion = Vec3{0.0, 0.0, 1.0};
    const bool has_block = !op.dim_block_items.empty();
    double tm_x = op.text_x;
    double tm_y = op.text_y;
    if (has_block && (tm_x != 0.0 || tm_y != 0.0) &&
        (type_code == 0x15 || type_code == 0x16)) {
        double dir_x = 1.0;
        double dir_y = 0.0;
        if (type_code == 0x16) {

            const double ax = op.x2 - op.x1;
            const double ay = op.y2 - op.y1;
            const double al = std::sqrt(ax * ax + ay * ay);
            dir_x = al < 1e-12 ? 1.0 : ax / al;
            dir_y = al < 1e-12 ? 0.0 : ay / al;
        } else {

            double rot = 0.0;
            if (!std::isnan(op.dim_rotation)) {
                rot = op.dim_rotation;
            } else {
                const double dx = std::fabs(op.x2 - op.x1);
                const double dy = std::fabs(op.y2 - op.y1);
                rot = (dx <= 1e-9 * std::max(1.0, dy) && dy > 1e-9)
                          ? 3.14159265358979323846 / 2.0
                          : 0.0;
            }
            dir_x = std::cos(rot);
            dir_y = std::sin(rot);
        }
        const double along = (tm_x - op.def_x) * dir_x + (tm_y - op.def_y) * dir_y;
        tm_x = op.def_x + dir_x * along;
        tm_y = op.def_y + dir_y * along;
    }

    if (type_code == 0x1A) {
        g.text_midpt_x = op.def_x;
        g.text_midpt_y = op.def_y;
    } else {
        g.text_midpt_x = tm_x;
        g.text_midpt_y = tm_y;
    }
    g.elevation = 0.0;

    g.text_flags = has_block ? (type_code == 0x16 ? 11 : 10)
                             : ((type_code == 0x1A || type_code == 0x18 || type_code == 0x17) ? 11 : 0);
    g.user_text = op.text;

    g.text_rotation =
        std::isnan(op.dim_text_rotation) ? 0.0 : op.dim_text_rotation;
    g.horiz_dir = 0.0;
    g.ins_scale = Vec3{1.0, 1.0, 1.0};
    g.ins_rotation = 0.0;
    g.attachment = 5;
    g.lspace_style = 1;
    g.lspace_factor = 1.0;
    g.act_measurement = op.measurement;
    g.clone_ins_pt_x = 0.0;
    g.clone_ins_pt_y = 0.0;
    switch (type_code) {
        case 0x15:
        case 0x16:
            g.points.push_back(Vec3{op.x1, op.y1, 0.0});
            g.points.push_back(Vec3{op.x2, op.y2, 0.0});
            g.points.push_back(Vec3{op.def_x, op.def_y, 0.0});
            break;
        case 0x19:
            g.points.push_back(Vec3{op.def_x, op.def_y, 0.0});
            g.points.push_back(Vec3{op.x2, op.y2, 0.0});
            break;
        case 0x1A:
            g.points.push_back(Vec3{op.x1, op.y1, 0.0});
            g.points.push_back(Vec3{op.x2, op.y2, 0.0});
            break;
        case 0x17:
            g.points.push_back(Vec3{op.def_x, op.def_y, 0.0});
            g.points.push_back(Vec3{op.x1, op.y1, 0.0});
            g.points.push_back(Vec3{op.x2, op.y2, 0.0});
            g.points.push_back(Vec3{op.x3, op.y3, 0.0});
            break;
        case 0x18:
            g.points.push_back(Vec3{op.def_x, op.def_y, 0.0});
            g.points.push_back(Vec3{op.x1, op.y1, 0.0});
            g.points.push_back(Vec3{op.x2, op.y2, 0.0});
            g.points.push_back(Vec3{op.x3, op.y3, 0.0});
            g.points.push_back(Vec3{op.x4, op.y4, 0.0});
            break;
        default:
            break;
    }
    g.oblique = 0.0;

    if (type_code == 0x15) {
        if (!std::isnan(op.dim_rotation)) {
            g.dim_rotation = op.dim_rotation;
        } else {
            const double dx = std::fabs(op.x2 - op.x1);
            const double dy = std::fabs(op.y2 - op.y1);
            g.dim_rotation = (dx <= 1e-9 * std::max(1.0, dy) && dy > 1e-9)
                                 ? 3.14159265358979323846 / 2.0
                                 : 0.0;
        }
    }
    g.leader_length = 0.0;
    WriteDimensionFrame(w, version, type_code, g, nullptr);
}

void WriteInsertBody(io::BitWriter& w, const EditOp& op, const FrameContext& ctx) {
    w.WriteBD(op.x1);
    w.WriteBD(op.y1);
    w.WriteBD(op.z1);
    w.WriteBB(2);
    w.WriteRD(op.scale);
    w.WriteBD(op.rotation);
    w.WriteBD(op.nx);
    w.WriteBD(op.ny);
    w.WriteBD(op.nz);
    const bool has_attribs = !ctx.insert_attrib_handles.empty();
    w.WriteB(has_attribs);
    if (has_attribs) {
        w.WriteBL(static_cast<std::int32_t>(ctx.insert_attrib_handles.size()));
    }
}

}

std::int16_t DimensionTypeCode(const std::string& subtype) noexcept {

    if (subtype == "linear") return 0x15;
    if (subtype == "aligned") return 0x16;
    if (subtype == "angular") return 0x17;
    if (subtype == "angular2ln") return 0x18;
    if (subtype == "radius") return 0x19;
    if (subtype == "diameter") return 0x1A;
    return 0;
}

bool IsDimensionTypeCode(std::int16_t type_code) noexcept {
    return type_code >= 0x14 && type_code <= 0x1A;
}

std::optional<std::vector<std::uint8_t>> BuildEntityFrame(
    DwgVersion version, std::uint64_t handle, std::int16_t type_code, const EditOp& op,
    const FrameContext& ctx, std::string* why) {
    const auto fail = [why](std::string reason) {
        if (why != nullptr) *why = std::move(reason);
        return std::nullopt;
    };
    if (handle == 0) return fail(std::string("句柄为 0"));
    if (!std::isfinite(op.height) || op.height < 0.0) {
        return fail(std::string("字高须为非负有限数"));
    }

    switch (op.kind) {
        case EditOp::Kind::kAddCircle:
        case EditOp::Kind::kAddArc:
            if (!std::isfinite(op.radius) || op.radius <= 0.0) {
                return fail(std::string("半径须为正有限数"));
            }
            if (!AllFinite3(op.x1, op.y1, op.z1)) return fail(std::string("圆心须为有限数"));
            break;
        case EditOp::Kind::kAddLine:
            if (!AllFinite3(op.x1, op.y1, op.z1) || !AllFinite3(op.x2, op.y2, op.z2)) {
                return fail(std::string("端点须为有限数"));
            }
            break;
        case EditOp::Kind::kAddEllipse:
            if (!std::isfinite(op.axis_ratio) || op.axis_ratio <= 0.0) {
                return fail(std::string("短长轴比须为正有限数"));
            }
            if (!AllFinite3(op.x2, op.y2, op.z2) ||
                (op.x2 == 0.0 && op.y2 == 0.0 && op.z2 == 0.0)) {
                return fail(std::string("长轴端点须为非零有限向量"));
            }
            if (!AllFinite3(op.x1, op.y1, op.z1)) return fail(std::string("圆心须为有限数"));
            break;
        case EditOp::Kind::kAddPoint:
            if (!AllFinite3(op.x1, op.y1, op.z1)) return fail(std::string("点位须为有限数"));
            break;
        case EditOp::Kind::kAddSolid:
            if (!AllFinite3(op.x1, op.y1, op.z1) || !AllFinite3(op.x2, op.y2, op.z2) ||
                !std::isfinite(op.x3) || !std::isfinite(op.y3) || !std::isfinite(op.x4) ||
                !std::isfinite(op.y4)) {
                return fail(std::string("角点须为有限数"));
            }
            break;
        case EditOp::Kind::kAddLeader:
            if (op.poly_xs.size() < 2 || op.poly_xs.size() != op.poly_ys.size()) {
                return fail(std::string("引线折点须为等长序列（至少 2 枚）"));
            }
            for (const double v : op.poly_xs) {
                if (!std::isfinite(v)) return fail(std::string("折点须为有限数"));
            }
            for (const double v : op.poly_ys) {
                if (!std::isfinite(v)) return fail(std::string("折点须为有限数"));
            }
            break;
        case EditOp::Kind::kAddTolerance:
            if (!std::isfinite(op.x1) || !std::isfinite(op.y1) || !std::isfinite(op.x2) ||
                !std::isfinite(op.y2)) {
                return fail(std::string("插入点/横向须为有限数"));
            }
            if (op.text.empty()) return fail(std::string("框内内容串为空"));
            break;
        case EditOp::Kind::kAddPolyline:
            if (op.poly_xs.size() < 2 || op.poly_xs.size() != op.poly_ys.size()) {
                return fail(std::string("多段线折点须为等长序列（至少 2 枚）"));
            }
            for (const double v : op.poly_xs) {
                if (!std::isfinite(v)) return fail(std::string("折点须为有限数"));
            }
            for (const double v : op.poly_ys) {
                if (!std::isfinite(v)) return fail(std::string("折点须为有限数"));
            }
            if (!std::isfinite(op.constant_width)) {
                return fail(std::string("常量宽须为有限数"));
            }
            if (op.bulges.size() > op.poly_xs.size() ||
                op.start_widths.size() != op.end_widths.size() ||
                (!op.start_widths.empty() && op.start_widths.size() > op.poly_xs.size())) {
                return fail(std::string("凸度/宽度序列与折点数不合"));
            }
            for (const double v : op.bulges) {
                if (!std::isfinite(v)) return fail(std::string("凸度须为有限数"));
            }
            for (const double v : op.start_widths) {
                if (!std::isfinite(v)) return fail(std::string("宽度须为有限数"));
            }
            for (const double v : op.end_widths) {
                if (!std::isfinite(v)) return fail(std::string("宽度须为有限数"));
            }
            break;
        case EditOp::Kind::kAddMText:
        case EditOp::Kind::kAddText:
            if (!std::isfinite(op.x1) || !std::isfinite(op.y1)) {
                return fail(std::string("插入点须为有限数"));
            }
            if (op.text.empty()) return fail(std::string("正文为空"));
            break;
        case EditOp::Kind::kAddDimension: {

            if (DimensionTypeCode(op.dim_kind) == 0) {
                return fail(std::string("射程外：addDimension.kind=「") + op.dim_kind +
                            "」不合法（linear/aligned/angular/radius/diameter）");
            }
            const double vals[] = {op.x1,      op.y1,      op.x2,      op.y2,
                                   op.x3,      op.y3,      op.x4,      op.y4,
                                   op.def_x,   op.def_y,   op.text_x,  op.text_y,
                                   op.measurement};
            for (const double v : vals) {
                if (!std::isfinite(v)) return fail(std::string("定义点/文字位/度量须为有限数"));
            }

            if (!std::isnan(op.dim_rotation) && !std::isfinite(op.dim_rotation)) {
                return fail(std::string("尺寸线角度须为有限数"));
            }

            if (!std::isnan(op.dim_text_rotation) && !std::isfinite(op.dim_text_rotation)) {
                return fail(std::string("标注文字角度须为有限数"));
            }

            for (const auto& item : op.dim_block_items) {
                if (item.type == DimBlockItem::Type::kText && item.text.empty()) {
                    return fail(std::string("块内容 text 原语的正文为空"));
                }
            }
            break;
        }
        case EditOp::Kind::kAddBlockReference:

            if (op.block_header_handle == 0) {
                return fail(
                    std::string("射程外：addBlockReference 的块头句柄为空（要块头句柄或块名）"));
            }
            if (!std::isfinite(op.x1) || !std::isfinite(op.y1) || !std::isfinite(op.z1) ||
                !std::isfinite(op.scale) || op.scale <= 0.0 || !std::isfinite(op.rotation) ||
                !std::isfinite(op.nx) || !std::isfinite(op.ny) || !std::isfinite(op.nz)) {
                return fail(
                    std::string("射程外：addBlockReference 的插入点/缩放非法（缩放须为正有限数）"));
            }
            if (version == DwgVersion::kAc1021) {
                return fail(std::string(
                    "射程外：addBlockReference 的 AC1021 目标腿被 ODA 拒容器（C# 同判据具名拒；"
                    "AC1024/27/32 再导出等式 PASS）—— ODA 侧修好前不放行"));
            }
            if (version == DwgVersion::kAc1015) {
                return fail(std::string(
                    "射程外：addBlockReference 的 R2000（AC1015）目标腿未接入"
                    "（链首同宽适配另票）；现服务 R2004 家族（AC1018/1024/1027/1032）"));
            }
            break;
        case EditOp::Kind::kAddSpline: {

            if (op.spline_degree < 1 || op.spline_degree > 25) {
                return fail(std::string(
                    "射程外：degree 须在 [1,25]（CAD 阶数上限；语料实测落 {2,3,5}）"));
            }
            if (op.poly_xs.empty() || op.poly_xs.size() != op.poly_ys.size()) {
                return fail(std::string("射程外：控制点 xs/ys 须为等长非空序列（控制点数 ≥ 1）"));
            }
            const std::size_t want_knots =
                op.poly_xs.size() + static_cast<std::size_t>(op.spline_degree) + 1;
            if (op.knots.size() != want_knots) {
                return fail(std::string(
                    "射程外：knots 长度须 = 控制点数(") +
                    std::to_string(op.poly_xs.size()) + ") + degree(" +
                    std::to_string(op.spline_degree) + ") + 1 = " +
                    std::to_string(want_knots) + "（B 样条标准不变量）");
            }
            if (!op.ctrl_z.empty() && op.ctrl_z.size() != op.poly_xs.size()) {
                return fail(std::string("射程外：ctrlZ 与控制点等长才发；留空 = 全平面"));
            }
            if (!op.weights.empty() && op.weights.size() != op.poly_xs.size()) {
                return fail(std::string(
                    "射程外：weights 与控制点等长才发（rational+weighted 两枚位随之置 1）"));
            }
            for (const double v : op.knots) {
                if (!std::isfinite(v)) {
                    return fail(std::string("射程外：SPLINE 参数含 NaN 或 Inf（结点）"));
                }
            }
            for (std::size_t i = 0; i < op.poly_xs.size(); ++i) {
                if (!std::isfinite(op.poly_xs[i]) || !std::isfinite(op.poly_ys[i]) ||
                    (!op.ctrl_z.empty() && !std::isfinite(op.ctrl_z[i])) ||
                    (!op.weights.empty() && !std::isfinite(op.weights[i]))) {
                    return fail(std::string(
                        "射程外：SPLINE 参数含 NaN 或 Inf（坐标/权）"));
                }
            }
            if (!std::isfinite(op.knot_tol) || !std::isfinite(op.ctrl_tol)) {
                return fail(std::string("射程外：SPLINE 参数含 NaN 或 Inf（两容差）"));
            }
            break;
        }
        case EditOp::Kind::kAddHatchSolid:
        case EditOp::Kind::kAddHatchPattern:
        case EditOp::Kind::kAddHatchPatternRings: {

            if (op.kind == EditOp::Kind::kAddHatchPatternRings) {
                if (op.rings.size() < 2 || op.rings.size() > 1000) {
                    return fail(std::string(
                        "射程外：rings 须为 2..1000 环（多环切片；单环走 addHatchPattern）"));
                }
                for (const auto& r : op.rings) {
                    if (r.xs.size() < 2 || r.xs.size() != r.ys.size()) {
                        return fail(std::string("射程外：每环 xs/ys 须为等长序列且折点数 ≥ 2"));
                    }
                    if (!r.bulges.empty() && r.bulges.size() != r.xs.size()) {
                        return fail(std::string("射程外：每环 bulges 与折点等长才发；留空 = 无凸度"));
                    }
                }
            } else {
                if (op.poly_xs.size() < 2 || op.poly_xs.size() != op.poly_ys.size()) {
                    return fail(std::string("射程外：xs/ys 须为等长序列且折点数 ≥ 2"));
                }
                if (!op.bulges.empty() && op.bulges.size() != op.poly_xs.size()) {
                    return fail(std::string("射程外：bulges 与折点等长才发；留空 = 无凸度"));
                }
            }
            if (op.kind != EditOp::Kind::kAddHatchSolid && op.pattern_name.empty()) {
                return fail(std::string(
                    "射程外：patternName 须为非空图案名（TV 空名与空 gradient_name 形冲突）"));
            }
            if (op.kind != EditOp::Kind::kAddHatchSolid) {
                if (op.pattern_lines.size() < 1 || op.pattern_lines.size() > 1000) {
                    return fail(std::string(
                        "射程外：lines 须为 1..1000 条定义线（图案填充无定义线 = 矛盾帧）"));
                }
                for (const auto& ln : op.pattern_lines) {
                    if (ln.dashes.size() > 1000) {
                        return fail(std::string("射程外：每条定义线 dash 数 ≤ 1000"));
                    }
                }
            }
            const auto finite_all = [](const std::vector<double>& vs) {
                for (const double v : vs) {
                    if (!std::isfinite(v)) return false;
                }
                return true;
            };
            bool finite = true;
            if (op.kind == EditOp::Kind::kAddHatchPatternRings) {
                for (const auto& r : op.rings) {
                    finite = finite && finite_all(r.xs) && finite_all(r.ys) &&
                             finite_all(r.bulges);
                }
            } else {
                finite = finite_all(op.poly_xs) && finite_all(op.poly_ys) &&
                         finite_all(op.bulges);
            }
            for (const auto& ln : op.pattern_lines) {
                finite = finite && std::isfinite(ln.angle) && std::isfinite(ln.base_x) &&
                         std::isfinite(ln.base_y) && std::isfinite(ln.off_x) &&
                         std::isfinite(ln.off_y) && finite_all(ln.dashes);
            }
            finite = finite && std::isfinite(op.elevation) && std::isfinite(op.pixel_size) &&
                     std::isfinite(op.pattern_angle) && std::isfinite(op.pattern_scale) &&
                     (!op.has_seed || (std::isfinite(op.seed_x) && std::isfinite(op.seed_y)));
            if (!finite) {
                return fail(std::string(
                    "射程外：HATCH 参数含 NaN 或 Inf（边界/凸度/定义线/标高/角/比例/"
                    "pixel_size/种子都须有限）"));
            }
            if (op.pixel_size < 0.0) {
                return fail(std::string("射程外：pixelSize 须 ≥ 0（DXF 47 是长度量；负值无语义）"));
            }
            if (!std::isfinite(op.pattern_scale) || op.pattern_scale <= 0.0 ||
                op.pattern_scale > 1e12) {
                return fail(std::string(
                    "射程外：patternScale 须为 (0, 1e12] 内的有限正数（DXF 41 是间距量）"));
            }
            break;
        }
        case EditOp::Kind::kDelete:
            return fail(std::string("delete 不由帧发射器处理"));
    }

    if (ctx.ltype_flags > 3) return fail(std::string("ltype_flags 越界（0..3）"));
    if (ctx.ltype_flags == 3 && ctx.ltype_handle == 0) {
        return fail(std::string("显式线型须给非零 LTYPE 句柄"));
    }
    {
        const int lw = ctx.line_weight_raw;
        if (!((lw >= 0 && lw <= 23) || lw == 29 || lw == 30 || lw == 31)) {
            return fail(std::string("线宽原码须为 0..23/29/30/31"));
        }
    }

    io::BitWriter body;
    body.WriteHandleRef(0, handle);

    if (op.kind == EditOp::Kind::kAddDimension && !op.style_overrides.empty() &&
        ctx.acad_appid_handle != 0 && !IsR2007Plus(version)) {
        const auto payload = BuildDstyleEedPayload(op.style_overrides);
        body.WriteBS(static_cast<std::int16_t>(payload.size()));
        body.WriteHandleRef(5, ctx.acad_appid_handle);
        for (const std::uint8_t b : payload) body.WriteRC(b);
        body.WriteBS(0);
    } else {
        body.WriteBS(0);
    }

    const bool r2000 = version == DwgVersion::kAc1015;
    body.WriteB(false);
    body.WriteBB(ctx.entmode);
    body.WriteBL(0);
    body.WriteB(r2000 ? false : true);
    if (version >= DwgVersion::kAc1027) body.WriteB(false);
    body.WriteBS(ctx.color);
    body.WriteBD(1.0);
    body.WriteBB(ctx.ltype_flags);
    body.WriteBB(0);
    if (IsR2007Plus(version)) {
        body.WriteBB(0);
        body.WriteRC(0);
    }
    if (IsR2010Plus(version)) {
        body.WriteB(false);
        body.WriteB(false);
        body.WriteB(false);
    }
    body.WriteBS(0);
    body.WriteRC(static_cast<std::uint8_t>(ctx.line_weight_raw));

    switch (type_code) {
        case kTypeLine: WriteLineBody(body, op); break;
        case kTypeCircle: WriteCircleBody(body, op); break;
        case kTypeArc: WriteArcBody(body, op); break;
        case kTypeEllipse: WriteEllipseBody(body, op); break;
        case kTypePoint: WritePointBody(body, op); break;
        case kTypeMText: WriteMTextBody(body, version, op); break;
        case kTypeText: WriteTextBody(body, version, op); break;
        case kTypeSolid: WriteSolidBody(body, op); break;
        case kTypeLeader: WriteLeaderBody(body, version, op); break;
        case kTypeTolerance: WriteToleranceBody(body, version, op); break;
        case kTypeLwPolyline: WritePolylineBody(body, version, op); break;
        case kTypeInsert: WriteInsertBody(body, op, ctx); break;

        case kTypeAttrib: WriteAttribBody(body, version, op); break;
        case kTypeSeqEnd: break;
        case kTypeSpline: WriteSyntheticSplineBody(body, version, op); break;
        case kTypeHatch: WriteSyntheticHatchBody(body, version, op); break;

        case 0x15:
        case 0x16:
        case 0x17:
        case 0x18:
        case 0x19:
        case 0x1A: WriteDimensionBody(body, version, type_code, op); break;
        default:
            return fail("类型码 " + std::to_string(type_code) + " 不在本手发射射程");
    }

    io::BitWriter handles;
    if (ctx.entmode == 0) handles.WriteHandleRef(4, ctx.owner_handle);
    if (r2000) {
        handles.WriteHandleRef(3, 0);
        handles.WriteHandleRef(4, 0);
        handles.WriteHandleRef(4, 0);
    }
    handles.WriteHandleRef(5, ctx.layer_handle);
    if (ctx.ltype_flags == 3) {

        handles.WriteHandleRef(5, ctx.ltype_handle);
    }
    if (type_code == kTypeLeader) {

        handles.WriteHandleRef(5, 0);
        handles.WriteHandleRef(5, 0);
    }
    if (type_code == kTypeTolerance) {

        handles.WriteHandleRef(5, 0);
    }
    if (type_code == kTypeText || type_code == kTypeMText || type_code == kTypeAttrib) {
        handles.WriteHandleRef(5, ctx.style_handle);
    }
    if (IsDimensionTypeCode(type_code)) {

        handles.WriteHandleRef(5, ctx.dimstyle_handle);
        handles.WriteHandleRef(5, ctx.dimblock_handle);
    }
    if (type_code == kTypeInsert) {

        handles.WriteHandleRef(3, op.block_header_handle);
        for (const auto ah : ctx.insert_attrib_handles) handles.WriteHandleRef(3, ah);
        if (ctx.insert_seqend_handle != 0) handles.WriteHandleRef(3, ctx.insert_seqend_handle);
    }

    const std::int64_t body_bits = body.BitPosition();
    const std::int64_t handle_bits = handles.BitPosition();
    const auto body_bytes = body.Take();
    const auto handle_bytes = handles.Take();

    io::BitWriter type_w;
    if (IsR2010Plus(version)) {
        type_w.WriteBOT(type_code);
    } else {
        type_w.WriteBS(type_code);
    }
    const std::int64_t type_bits = type_w.BitPosition();
    auto type_bytes = type_w.Take();

    io::BitWriter main;
    main.AlignByte();
    const std::size_t ms_start = main.BytePosition();
    if (!IsR2010Plus(version)) {

        const std::int64_t total_bits = type_bits + 32 + body_bits + handle_bits;
        const std::uint32_t size = static_cast<std::uint32_t>((total_bits + 7) / 8);
        main.WriteMS(size);
        main.CopyBitsFrom(type_bytes, 0, type_bits);
        main.WriteRL(static_cast<std::uint32_t>(type_bits + 32 + body_bits));
        main.CopyBitsFrom(body_bytes, 0, body_bits);
        main.CopyBitsFrom(handle_bytes, 0, handle_bits);
        main.AlignByte();
    } else {

        const std::int64_t p = type_bits + body_bits;
        const std::int64_t q = p + handle_bits;
        const int pad = static_cast<int>((8 - (q % 8)) % 8);
        const std::uint32_t size = static_cast<std::uint32_t>((q + pad) / 8);
        const std::uint32_t hs = static_cast<std::uint32_t>(handle_bits + pad);
        if (size == 0) return fail("空帧");
        main.WriteMS(size);
        main.WriteUMC(hs);
        main.CopyBitsFrom(type_bytes, 0, type_bits);
        main.CopyBitsFrom(body_bytes, 0, body_bits);
        main.CopyBitsFrom(handle_bytes, 0, handle_bits);
        main.AlignByte();
    }
    main.WriteCrc16DwgFrom(ms_start);
    return main.Take();
}

}
