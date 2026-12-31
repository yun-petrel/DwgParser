#include "dwg/api/editor.hpp"
#include "dwg/api/dimension_plan.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "database_impl.hpp"
#include "database_projection.hpp"
#include "dwg/api/edit_ops_apply.hpp"
#include "dwg/core/edit/edit_session.hpp"
#include "dwg/core/model/aci_palette.hpp"
#include "dwg/core/model/entity.hpp"
#include "dwg/core/model/entities/arc.hpp"
#include "dwg/core/model/entities/circle.hpp"
#include "dwg/core/model/entities/dimension.hpp"
#include "dwg/core/model/entities/ellipse.hpp"
#include "dwg/core/model/entities/insert.hpp"
#include "dwg/core/model/entities/infinite_line.hpp"
#include "dwg/core/model/entities/line.hpp"
#include "dwg/core/model/entities/lw_polyline.hpp"
#include "dwg/core/model/entities/mleader.hpp"
#include "dwg/core/model/entities/object_style_records.hpp"
#include "dwg/core/model/entities/polyline_3d.hpp"
#include "dwg/core/model/entities/spline.hpp"
#include "dwg/core/model/entities/symbol_tables.hpp"
#include "dwg/core/model/entities/text.hpp"
#include "dwg/core/model/entities/wipeout.hpp"
#include "dwg/core/model/matrix2d.hpp"
#include "dwg/core/objects/entity_factory.hpp"
#include "dwg/core/objects/nurbs_sampler.hpp"
#include "dwg/rendering/lineweight.hpp"
#include "dwg/rendering/shx_text_shapes.hpp"

namespace dwg::api {
namespace {

static_assert(static_cast<std::uint8_t>(LinetypeSlot::ByLayer) ==
              static_cast<std::uint8_t>(dwg::core::edit::LinetypeSlot::kByLayer));
static_assert(static_cast<std::uint8_t>(LinetypeSlot::ByBlock) ==
              static_cast<std::uint8_t>(dwg::core::edit::LinetypeSlot::kByBlock));
static_assert(static_cast<std::uint8_t>(LinetypeSlot::Continuous) ==
              static_cast<std::uint8_t>(dwg::core::edit::LinetypeSlot::kContinuous));
static_assert(static_cast<std::uint8_t>(LinetypeSlot::Explicit) ==
              static_cast<std::uint8_t>(dwg::core::edit::LinetypeSlot::kExplicit));

using dwg::core::EntityHandle;
using dwg::core::Vec2;
using dwg::core::Vec3;
using dwg::core::edit::EditCommand;
using dwg::core::edit::EditKind;
using dwg::core::edit::EditSession;

Vec3 ToVec3(const Point& p) { return Vec3{p.x, p.y, p.z}; }
Point ToPoint(const Vec3& v) { return Point{v.x, v.y, v.z}; }

struct PickBulgeArc {
    double cx = 0.0;
    double cy = 0.0;
    double r = 0.0;
    double a0 = 0.0;
    double sweep = 0.0;
};

[[nodiscard]] double PickNormAngle(double a);

[[nodiscard]] bool PickBulgeArcFromSegment(const Point& a, const Point& b, double bulge,
                                           PickBulgeArc* arc);

[[nodiscard]] bool PickSnapshotPolylineHit(const std::vector<Point>& vertices,
                                           const std::vector<double>& bulges, bool closed,
                                           const Point& probe, double tolerance,
                                           bool planar = false) {
    if (!(tolerance >= 0.0) || !std::isfinite(tolerance)) return false;
    if (!std::isfinite(probe.x) || !std::isfinite(probe.y) || !std::isfinite(probe.z))
        return false;
    if (vertices.empty()) return false;
    if (vertices.size() == 1) {
        const Point& a = vertices[0];
        const double d_xy = std::hypot(probe.x - a.x, probe.y - a.y);
        if (planar) return d_xy <= tolerance;
        return std::hypot(d_xy, probe.z - a.z) <= tolerance;
    }
    const std::size_t n = vertices.size();
    const std::size_t seg_count = closed ? n : n - 1;
    for (std::size_t i = 0; i < seg_count; ++i) {
        const Point& a = vertices[i];
        const Point& b = vertices[(i + 1) % n];
        if (!std::isfinite(a.x) || !std::isfinite(a.y) || !std::isfinite(a.z) ||
            !std::isfinite(b.x) || !std::isfinite(b.y) || !std::isfinite(b.z))
            continue;
        const double bulge = i < bulges.size() ? bulges[i] : 0.0;
        PickBulgeArc arc{};
        if (std::isfinite(bulge) && bulge != 0.0 &&
            PickBulgeArcFromSegment(a, b, bulge, &arc)) {
            const double dcx = probe.x - arc.cx;
            const double dcy = probe.y - arc.cy;
            const double dc = std::hypot(dcx, dcy);
            const double rel = PickNormAngle(std::atan2(dcy, dcx) - arc.a0);
            const double d_xy =
                (dc > 0.0 && rel <= arc.sweep + 1e-12)
                    ? std::abs(dc - arc.r)
                    : std::min(std::hypot(probe.x - a.x, probe.y - a.y),
                               std::hypot(probe.x - b.x, probe.y - b.y));
            if (d_xy > tolerance) continue;
            if (planar) return true;
            if (std::abs(probe.z - a.z) <= tolerance) return true;
            continue;
        }
        const double dx = b.x - a.x;
        const double dy = b.y - a.y;
        const double len2 = dx * dx + dy * dy;
        double t = 0.0;
        if (len2 > 1e-24 && std::isfinite(len2)) {
            t = std::clamp(((probe.x - a.x) * dx + (probe.y - a.y) * dy) / len2, 0.0,
                           1.0);
        } else {

            const double dz = b.z - a.z;
            if (std::abs(dz) > 1e-12 && std::isfinite(dz)) {
                t = std::clamp((probe.z - a.z) / dz, 0.0, 1.0);
            }
        }
        if (std::hypot(probe.x - (a.x + t * dx), probe.y - (a.y + t * dy)) > tolerance)
            continue;
        if (!planar) {
            const double z = a.z + t * (b.z - a.z);
            if (std::abs(probe.z - z) <= tolerance) return true;
        } else {
            return true;
        }
    }
    return false;
}

[[nodiscard]] bool IsVertexPolylineType(const std::string& type) {
    return type == "Polyline2D" || type == "Polyline3D";
}

struct PickQuad;
[[nodiscard]] bool PickDimensionPointHit(const EntityInfo& e, double px, double py, double pz,
                                         double tolerance, bool planar, bool* modeled);
[[nodiscard]] bool PickDimensionContainedInQuad(const EntityInfo& e, const PickQuad& quad,
                                                bool* modeled);
[[nodiscard]] bool PickDimensionTouchesQuad(const EntityInfo& e, const PickQuad& quad,
                                            bool* modeled);

[[nodiscard]] double PlanarPickZ(const EntityInfo& e) {
    auto nonzero_finite = [](double v) { return std::isfinite(v) && v != 0.0; };
    if (nonzero_finite(e.elevation)) return e.elevation;
    if (nonzero_finite(e.center.z)) return e.center.z;
    if (nonzero_finite(e.start.z)) return e.start.z;
    for (const Point& v : e.vertices) {
        if (nonzero_finite(v.z)) return v.z;
    }
    return std::isfinite(e.elevation) ? e.elevation : 0.0;
}

[[nodiscard]] std::vector<std::uint64_t> PickWorldCommon(
    const dwg::core::Document& document, std::span<const EntityInfo> world_entities,
    std::span<const BlockXform> world_xforms, Point probe, double tolerance, bool planar) {

    constexpr double kMinAvgScale = 1e-12;
    std::vector<std::uint64_t> hits;
    const std::size_t n = std::min(world_entities.size(), world_xforms.size());
    hits.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        const EntityInfo& e = world_entities[i];
        if (e.is_erased || e.invisible) continue;
        const std::optional<BlockXform> inv = world_xforms[i].Inverse();
        if (!inv.has_value()) continue;
        const dwg::core::Entity* core_e = document.FindEntity(e.handle);
        if (core_e == nullptr) continue;
        Point local = inv->Apply(probe);
        const double scale = std::max(world_xforms[i].AvgScale(), kMinAvgScale);
        if (IsVertexPolylineType(e.type) && !e.vertices.empty()) {

            if (PickSnapshotPolylineHit(e.vertices, e.bulges, e.closed, local,
                                        tolerance / scale, planar))
                hits.push_back(e.handle);
            continue;
        }
        if (e.type == "Dimension") {

            bool dim_modeled = false;
            const bool dim_hit = PickDimensionPointHit(e, local.x, local.y, local.z,
                                                       tolerance / scale, planar, &dim_modeled);
            if (dim_modeled) {
                if (dim_hit) hits.push_back(e.handle);
                continue;
            }
        }
        if (planar) local.z = PlanarPickZ(e);

        if (core_e->HitTest(ToVec3(local), tolerance / scale)) hits.push_back(e.handle);
    }
    return hits;
}

[[nodiscard]] bool NewEntityLayerValid(const Editor& ed, std::uint64_t layer_handle) {
    return layer_handle == 0 || !ed.LayerName(layer_handle).empty();
}

std::string HexTrueColor(std::uint32_t value) {
    std::ostringstream os;
    os << "0x" << std::hex << std::uppercase << value;
    return os.str();
}

const char* KindName(EditKind kind) noexcept {
    switch (kind) {
        case EditKind::kAdd: return "Add";
        case EditKind::kRemove: return "Remove";
        case EditKind::kApply: return "Edit";
        case EditKind::kApplyMany: return "GroupEdit";
    }
    return "Edit";
}

}

class Editor::Impl {
public:
    explicit Impl(Database& owner) : db(owner), session(owner.impl_->document) {

        dwg::core::objects::EnsureBuiltinEntitiesRegistered(
            dwg::core::objects::EntityFactory::Instance());
    }

    void InvalidateSnapshot() {
        db.impl_->entities_projected = false;
        db.impl_->NotifyChanged();
    }

    Database& db;
    EditSession session;
};

Editor::Editor(Database& db) : impl_(std::make_unique<Impl>(db)) {}
Editor::~Editor() = default;
Editor::Editor(Editor&&) noexcept = default;
Editor& Editor::operator=(Editor&&) noexcept = default;

std::vector<std::uint64_t> Editor::Pick(Point at, double tolerance) const {
    std::vector<std::uint64_t> hits;
    const Vec3 probe = ToVec3(at);

    const auto& infos = impl_->db.Entities();
    std::unordered_map<std::uint64_t, const EntityInfo*> info_by_handle;
    info_by_handle.reserve(infos.size());
    for (const auto& info : infos) info_by_handle.emplace(info.handle, &info);
    for (const auto& e : impl_->db.impl_->document.Entities()) {
        if (!e) continue;
        const auto it = info_by_handle.find(e->HandleId());
        const EntityInfo* info = it != info_by_handle.end() ? it->second : nullptr;

        if (info != nullptr && (info->is_erased || info->invisible)) continue;
        if (info != nullptr && IsVertexPolylineType(info->type) && !info->vertices.empty()) {
            if (PickSnapshotPolylineHit(info->vertices, info->bulges, info->closed, at,
                                        tolerance))
                hits.push_back(e->HandleId());
            continue;
        }

        if (info != nullptr && info->type == "Dimension") {
            bool dim_modeled = false;
            const bool dim_hit = PickDimensionPointHit(*info, at.x, at.y, at.z, tolerance,
                                                       false, &dim_modeled);
            if (dim_modeled) {
                if (dim_hit) hits.push_back(e->HandleId());
                continue;
            }
        }

        if (e->HitTest(probe, tolerance)) hits.push_back(e->HandleId());
    }
    return hits;
}

std::uint64_t Editor::PickFirst(Point at, double tolerance) const {
    const auto hits = Pick(at, tolerance);
    return hits.empty() ? 0 : hits.front();
}

std::vector<std::uint64_t> Editor::PickWorld(
    std::span<const EntityInfo> world_entities,
    std::span<const BlockXform> world_xforms, Point probe, double tolerance) const {
    return PickWorldCommon(impl_->db.impl_->document, world_entities, world_xforms, probe,
                           tolerance, false);
}

std::vector<std::uint64_t> Editor::PickWorldPlanar(
    std::span<const EntityInfo> world_entities,
    std::span<const BlockXform> world_xforms, Point probe, double tolerance) const {
    return PickWorldCommon(impl_->db.impl_->document, world_entities, world_xforms, probe,
                           tolerance, true);
}

namespace {

constexpr double kPickTwoPi = 6.28318530717958647692;
constexpr double kPickTol = 1e-9;

struct PickP2 {
    double x = 0.0;
    double y = 0.0;
};

struct PickQuad {
    std::array<PickP2, 4> p{};
};

[[nodiscard]] double PickNormAngle(double a) {
    a = std::fmod(a, kPickTwoPi);
    if (a < 0.0) a += kPickTwoPi;
    return a;
}

[[nodiscard]] bool PickBulgeArcFromSegment(const Point& a, const Point& b, double bulge,
                                           PickBulgeArc* arc) {
    if (arc == nullptr || !std::isfinite(bulge) || bulge == 0.0) return false;
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double chord = std::hypot(dx, dy);
    if (!(chord > 1e-15) || !std::isfinite(chord)) return false;
    const double sweep_signed = 4.0 * std::atan(bulge);
    const double r_signed = chord * (1.0 + bulge * bulge) / (4.0 * bulge);
    const double h = chord * (1.0 - bulge * bulge) / (4.0 * bulge);
    const double cx = (a.x + b.x) * 0.5 + (-dy / chord) * h;
    const double cy = (a.y + b.y) * 0.5 + (dx / chord) * h;
    const double r = std::abs(r_signed);
    if (!(r > 0.0) || !std::isfinite(r) || !std::isfinite(cx) || !std::isfinite(cy) ||
        !std::isfinite(sweep_signed))
        return false;
    const double start_angle = std::atan2(a.y - cy, a.x - cx);
    arc->cx = cx;
    arc->cy = cy;
    arc->r = r;
    arc->a0 = sweep_signed >= 0.0 ? start_angle : start_angle + sweep_signed;
    arc->sweep = std::abs(sweep_signed);
    return true;
}

[[nodiscard]] double PickOrientDist(PickP2 a, PickP2 b, PickP2 c) {
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double len = std::hypot(dx, dy);
    if (!(len > 0.0) || !std::isfinite(len)) return 0.0;
    return (dx * (c.y - a.y) - dy * (c.x - a.x)) / len;
}

[[nodiscard]] bool PickPointOnSegment(PickP2 p, PickP2 a, PickP2 b) {
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double len2 = dx * dx + dy * dy;
    if (!(len2 > 1e-24)) return std::hypot(p.x - a.x, p.y - a.y) <= kPickTol;
    const double t = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / len2, 0.0, 1.0);
    const double cx = a.x + t * dx;
    const double cy = a.y + t * dy;
    return std::hypot(p.x - cx, p.y - cy) <= kPickTol * (1.0 + std::sqrt(len2));
}

[[nodiscard]] bool PickSegmentsIntersect(PickP2 a, PickP2 b, PickP2 c, PickP2 d) {
    const double o1 = PickOrientDist(a, b, c);
    const double o2 = PickOrientDist(a, b, d);
    const double o3 = PickOrientDist(c, d, a);
    const double o4 = PickOrientDist(c, d, b);
    const bool straddle1 = (o1 > kPickTol && o2 < -kPickTol) || (o1 < -kPickTol && o2 > kPickTol);
    const bool straddle2 = (o3 > kPickTol && o4 < -kPickTol) || (o3 < -kPickTol && o4 > kPickTol);
    if (straddle1 && straddle2) return true;
    if (std::abs(o1) <= kPickTol && PickPointOnSegment(c, a, b)) return true;
    if (std::abs(o2) <= kPickTol && PickPointOnSegment(d, a, b)) return true;
    if (std::abs(o3) <= kPickTol && PickPointOnSegment(a, c, d)) return true;
    if (std::abs(o4) <= kPickTol && PickPointOnSegment(b, c, d)) return true;
    return false;
}

[[nodiscard]] bool PickPointInQuad(PickP2 p, const PickQuad& q) {
    double area2 = 0.0;
    for (int i = 0; i < 4; ++i) {
        const PickP2& a = q.p[i];
        const PickP2& b = q.p[(i + 1) % 4];
        area2 += a.x * b.y - b.x * a.y;
    }
    if (!(std::abs(area2) > 1e-18) || !std::isfinite(area2)) return false;
    const double sign = area2 > 0.0 ? 1.0 : -1.0;
    for (int i = 0; i < 4; ++i) {
        const PickP2& a = q.p[i];
        const PickP2& b = q.p[(i + 1) % 4];
        const double eps = kPickTol * (1.0 + std::hypot(b.x - a.x, b.y - a.y));
        if (PickOrientDist(a, b, p) * sign < -eps) return false;
    }
    return true;
}

[[nodiscard]] bool PickSegmentTouchesQuad(PickP2 a, PickP2 b, const PickQuad& q) {
    if (PickPointInQuad(a, q) || PickPointInQuad(b, q)) return true;
    for (int i = 0; i < 4; ++i) {
        if (PickSegmentsIntersect(a, b, q.p[i], q.p[(i + 1) % 4])) return true;
    }
    return false;
}

[[nodiscard]] bool PickAngleInCcwArc(double angle, double a0, double sweep) {
    const double diff = PickNormAngle(angle - a0);
    return diff <= sweep + 1e-9 || diff >= kPickTwoPi - 1e-9;
}

[[nodiscard]] bool PickCircleArcTouchesQuad(PickP2 c, double r, double a0, double sweep,
                                            const PickQuad& q) {
    if (!(r > 0.0) || !std::isfinite(r) || !std::isfinite(c.x) || !std::isfinite(c.y))
        return false;
    sweep = std::clamp(sweep, 0.0, kPickTwoPi);
    const bool full = sweep >= kPickTwoPi - 1e-9;
    const double start = PickNormAngle(a0);
    const auto angle_ok = [&](double angle) {
        if (full) return true;
        return PickAngleInCcwArc(PickNormAngle(angle), start, sweep);
    };
    for (int i = 0; i < 4; ++i) {
        const PickP2 a = q.p[i];
        const PickP2 b = q.p[(i + 1) % 4];
        const double dx = b.x - a.x;
        const double dy = b.y - a.y;
        const double qa = dx * dx + dy * dy;
        if (!(qa > 1e-24)) {
            const double d = std::hypot(a.x - c.x, a.y - c.y);
            if (std::abs(d - r) <= kPickTol * (1.0 + r) &&
                angle_ok(std::atan2(a.y - c.y, a.x - c.x)))
                return true;
            continue;
        }
        const double fx = a.x - c.x;
        const double fy = a.y - c.y;
        const double qb = 2.0 * (fx * dx + fy * dy);
        const double qc = fx * fx + fy * fy - r * r;
        double disc = qb * qb - 4.0 * qa * qc;
        const double disc_tol =
            kPickTol * (std::abs(qb * qb) + std::abs(4.0 * qa * qc) + 1e-30);
        if (disc < -disc_tol) continue;
        if (disc < 0.0) disc = 0.0;
        const double root = std::sqrt(disc);
        const double us[2] = {(-qb - root) / (2.0 * qa), (-qb + root) / (2.0 * qa)};
        for (int k = 0; k < 2; ++k) {
            const double u = us[k];
            if (u < -1e-9 || u > 1.0 + 1e-9) continue;
            if (k == 1 && std::abs(us[1] - us[0]) <= 1e-12) continue;
            const PickP2 hit{a.x + u * dx, a.y + u * dy};
            if (angle_ok(std::atan2(hit.y - c.y, hit.x - c.x))) return true;
        }
    }
    const double sample_angle = full ? 0.0 : start + sweep * 0.5;
    const PickP2 sample{c.x + r * std::cos(sample_angle), c.y + r * std::sin(sample_angle)};
    return PickPointInQuad(sample, q);
}

[[nodiscard]] bool PickSplineCurveSamples(const dwg::core::Spline& spline,
                                          std::vector<PickP2>* out) {
    if (out == nullptr) return false;
    std::vector<Vec3> curve;
    if (!spline.TrySampleCurve(128, &curve) || curve.size() < 2) return false;
    out->reserve(curve.size());
    for (const Vec3& p : curve) out->push_back(PickP2{p.x, p.y});
    return true;
}

[[nodiscard]] bool PickCrossingGeometryHit(const dwg::core::Entity& entity,
                                           const PickQuad& quad, bool* modeled) {
    if (const auto* line = dynamic_cast<const dwg::core::Line*>(&entity)) {
        const Vec3 s = line->Start();
        const Vec3 e = line->End();
        *modeled = true;
        return PickSegmentTouchesQuad(PickP2{s.x, s.y}, PickP2{e.x, e.y}, quad);
    }
    if (const auto* circle = dynamic_cast<const dwg::core::Circle*>(&entity)) {
        const Vec3 c = circle->Center();
        const double r = circle->Radius();
        if (!(r > 0.0) || !std::isfinite(r)) return false;
        *modeled = true;
        return PickCircleArcTouchesQuad(PickP2{c.x, c.y}, r, 0.0, kPickTwoPi, quad);
    }
    if (const auto* arc = dynamic_cast<const dwg::core::Arc*>(&entity)) {
        const Vec3 c = arc->Center();
        const double r = arc->Radius();
        const double sweep = arc->SweepAngle();
        if (!(r > 0.0) || !std::isfinite(r) || !std::isfinite(sweep)) return false;
        *modeled = true;
        return PickCircleArcTouchesQuad(PickP2{c.x, c.y}, r, arc->StartAngle(), sweep, quad);
    }
    if (const auto* ellipse = dynamic_cast<const dwg::core::Ellipse*>(&entity)) {
        const Vec2 center = ellipse->Center();
        const Vec3 major = ellipse->MajorAxis();
        const double ratio = ellipse->AxisRatio();
        const double len2 = major.x * major.x + major.y * major.y;
        if (!(len2 > 1e-24) || !std::isfinite(len2) || !(ratio > 0.0) ||
            !std::isfinite(ratio))
            return false;
        const double ax = major.x;
        const double ay = major.y;
        const double bx = -ay * ratio;
        const double by = ax * ratio;
        const double det = ax * by - bx * ay;
        if (!(std::abs(det) > 1e-24) || !std::isfinite(det)) return false;

        PickQuad unit{};
        for (int i = 0; i < 4; ++i) {
            const double dx = quad.p[i].x - center.x;
            const double dy = quad.p[i].y - center.y;
            unit.p[i] = PickP2{(by * dx - bx * dy) / det, (-ay * dx + ax * dy) / det};
        }
        const double t0 = ellipse->StartAngle();
        const double t1 = ellipse->EndAngle();
        double a0 = 0.0;
        double sweep = kPickTwoPi;
        if (std::isfinite(t0) && std::isfinite(t1) && t1 > t0) {
            const double span = t1 - t0;
            if (span > 0.0 && span < kPickTwoPi - 1e-9) {
                a0 = PickNormAngle(t0);
                sweep = span;
            }
        }
        *modeled = true;
        return PickCircleArcTouchesQuad(PickP2{0.0, 0.0}, 1.0, a0, sweep, unit);
    }
    if (const auto* spline = dynamic_cast<const dwg::core::Spline*>(&entity)) {

        std::vector<PickP2> pts;
        if (!PickSplineCurveSamples(*spline, &pts)) return false;
        *modeled = true;
        for (std::size_t i = 0; i + 1 < pts.size(); ++i)
            if (PickSegmentTouchesQuad(pts[i], pts[i + 1], quad)) return true;
        return false;
    }
    if (const auto* poly = dynamic_cast<const dwg::core::LwPolyline*>(&entity)) {
        const auto& pts = poly->Points();
        const auto& bulges = poly->Bulges();
        if (pts.empty()) return false;
        *modeled = true;
        if (pts.size() == 1) return PickPointInQuad(PickP2{pts[0].x, pts[0].y}, quad);
        const std::size_t n = pts.size();
        const std::size_t seg_count = poly->Closed() ? n : n - 1;
        for (std::size_t i = 0; i < seg_count; ++i) {
            const PickP2 a{pts[i].x, pts[i].y};
            const PickP2 b{pts[(i + 1) % n].x, pts[(i + 1) % n].y};
            const double bulge = i < bulges.size() ? bulges[i] : 0.0;
            if (!std::isfinite(bulge)) return false;
            if (bulge == 0.0) {
                if (PickSegmentTouchesQuad(a, b, quad)) return true;
                continue;
            }
            const double dx = b.x - a.x;
            const double dy = b.y - a.y;
            const double chord = std::hypot(dx, dy);
            if (!(chord > 1e-15)) continue;
            const double sweep_signed = 4.0 * std::atan(bulge);
            const double r_signed = chord * (1.0 + bulge * bulge) / (4.0 * bulge);
            const double h = chord * (1.0 - bulge * bulge) / (4.0 * bulge);
            const PickP2 center{(a.x + b.x) * 0.5 + (-dy / chord) * h,
                                (a.y + b.y) * 0.5 + (dx / chord) * h};
            const double r = std::abs(r_signed);
            if (!(r > 0.0) || !std::isfinite(r)) continue;
            const double start_angle = std::atan2(a.y - center.y, a.x - center.x);
            const double a0 =
                sweep_signed >= 0.0 ? start_angle : start_angle + sweep_signed;
            const double sweep = std::abs(sweep_signed);
            if (PickCircleArcTouchesQuad(center, r, a0, sweep, quad)) return true;
        }
        return false;
    }
    *modeled = false;
    return false;
}

struct PickArcParams {
    PickP2 c{};
    PickP2 u{};
    PickP2 v{};
    double a0 = 0.0;
    double sweep = 0.0;
};

[[nodiscard]] bool PickArcContainedInQuad(const PickArcParams& arc, const PickQuad& q) {
    double area2 = 0.0;
    for (int i = 0; i < 4; ++i) {
        const PickP2& a = q.p[i];
        const PickP2& b = q.p[(i + 1) % 4];
        area2 += a.x * b.y - b.x * a.y;
    }
    if (!(std::abs(area2) > 1e-18) || !std::isfinite(area2)) return false;
    const double sign = area2 > 0.0 ? 1.0 : -1.0;
    const double sweep = std::clamp(arc.sweep, 0.0, kPickTwoPi);
    const bool full = sweep >= kPickTwoPi - 1e-9;
    const double coord_scale =
        1.0 + std::abs(arc.c.x) + std::abs(arc.c.y) +
        std::hypot(arc.u.x, arc.u.y) + std::hypot(arc.v.x, arc.v.y);
    for (int i = 0; i < 4; ++i) {
        const PickP2& a = q.p[i];
        const PickP2& b = q.p[(i + 1) % 4];
        const double dx = b.x - a.x;
        const double dy = b.y - a.y;
        const double len = std::hypot(dx, dy);
        if (!(len > 1e-18) || !std::isfinite(len)) continue;
        const double eps = kPickTol * (1.0 + len + coord_scale);

        const double K = (dx * (arc.c.y - a.y) - dy * (arc.c.x - a.x)) / len;
        const double A = (dx * arc.u.y - dy * arc.u.x) / len;
        const double B = (dx * arc.v.y - dy * arc.v.x) / len;
        double mn = 0.0;
        if (full) {
            mn = sign * (K - std::hypot(A, B));
        } else {
            const auto val = [&](double t) {
                return sign * (K + A * std::cos(t) + B * std::sin(t));
            };
            mn = std::min(val(arc.a0), val(arc.a0 + sweep));
            if (A != 0.0 || B != 0.0) {
                const double t_ext = std::atan2(B, A);
                const double cands[2] = {t_ext, t_ext + 3.14159265358979323846};
                for (const double t : cands) {
                    const double rel = PickNormAngle(t - arc.a0);
                    if (rel <= sweep + 1e-12) mn = std::min(mn, val(arc.a0 + rel));
                }
            }
        }
        if (mn < -eps) return false;
    }
    return true;
}

[[nodiscard]] bool PickWindowGeometryContained(const dwg::core::Entity& entity,
                                               const PickQuad& quad, bool* modeled) {
    if (const auto* line = dynamic_cast<const dwg::core::Line*>(&entity)) {
        const Vec3 s = line->Start();
        const Vec3 e = line->End();
        *modeled = true;
        return PickPointInQuad(PickP2{s.x, s.y}, quad) &&
               PickPointInQuad(PickP2{e.x, e.y}, quad);
    }
    if (const auto* circle = dynamic_cast<const dwg::core::Circle*>(&entity)) {
        const Vec3 c = circle->Center();
        const double r = circle->Radius();
        if (!(r > 0.0) || !std::isfinite(r) || !std::isfinite(c.x) || !std::isfinite(c.y))
            return false;
        *modeled = true;
        const PickArcParams arc{PickP2{c.x, c.y}, PickP2{r, 0.0}, PickP2{0.0, r},
                                0.0, kPickTwoPi};
        return PickArcContainedInQuad(arc, quad);
    }
    if (const auto* arc = dynamic_cast<const dwg::core::Arc*>(&entity)) {
        const Vec3 c = arc->Center();
        const double r = arc->Radius();
        const double sweep = arc->SweepAngle();
        if (!(r > 0.0) || !std::isfinite(r) || !std::isfinite(sweep) ||
            !std::isfinite(c.x) || !std::isfinite(c.y))
            return false;
        *modeled = true;
        const PickArcParams p{PickP2{c.x, c.y}, PickP2{r, 0.0}, PickP2{0.0, r},
                              arc->StartAngle(), sweep};
        return PickArcContainedInQuad(p, quad);
    }
    if (const auto* ellipse = dynamic_cast<const dwg::core::Ellipse*>(&entity)) {
        const Vec2 center = ellipse->Center();
        const Vec3 major = ellipse->MajorAxis();
        const double ratio = ellipse->AxisRatio();
        const double len2 = major.x * major.x + major.y * major.y;
        if (!(len2 > 1e-24) || !std::isfinite(len2) || !(ratio > 0.0) ||
            !std::isfinite(ratio) || !std::isfinite(center.x) || !std::isfinite(center.y))
            return false;
        const double ax = major.x;
        const double ay = major.y;
        const double bx = -ay * ratio;
        const double by = ax * ratio;
        const double det = ax * by - bx * ay;
        if (!(std::abs(det) > 1e-24) || !std::isfinite(det)) return false;
        const double t0 = ellipse->StartAngle();
        const double t1 = ellipse->EndAngle();
        double a0 = 0.0;
        double sweep = kPickTwoPi;
        if (std::isfinite(t0) && std::isfinite(t1) && t1 > t0) {
            const double span = t1 - t0;
            if (span > 0.0 && span < kPickTwoPi - 1e-9) {
                a0 = PickNormAngle(t0);
                sweep = span;
            }
        }
        *modeled = true;
        const PickArcParams p{PickP2{center.x, center.y}, PickP2{ax, ay}, PickP2{bx, by},
                              a0, sweep};
        return PickArcContainedInQuad(p, quad);
    }
    if (const auto* spline = dynamic_cast<const dwg::core::Spline*>(&entity)) {

        std::vector<PickP2> pts;
        if (!PickSplineCurveSamples(*spline, &pts)) return false;
        *modeled = true;
        for (const PickP2& pt : pts)
            if (!PickPointInQuad(pt, quad)) return false;
        return true;
    }
    if (const auto* poly = dynamic_cast<const dwg::core::LwPolyline*>(&entity)) {
        const auto& pts = poly->Points();
        const auto& bulges = poly->Bulges();
        if (pts.empty()) return false;
        *modeled = true;
        if (pts.size() == 1) return PickPointInQuad(PickP2{pts[0].x, pts[0].y}, quad);
        const std::size_t n = pts.size();
        const std::size_t seg_count = poly->Closed() ? n : n - 1;
        for (std::size_t i = 0; i < seg_count; ++i) {
            const PickP2 a{pts[i].x, pts[i].y};
            const PickP2 b{pts[(i + 1) % n].x, pts[(i + 1) % n].y};
            const double bulge = i < bulges.size() ? bulges[i] : 0.0;
            if (!std::isfinite(bulge)) return false;
            if (bulge == 0.0) {
                if (!PickPointInQuad(a, quad) || !PickPointInQuad(b, quad)) return false;
                continue;
            }
            const double dx = b.x - a.x;
            const double dy = b.y - a.y;
            const double chord = std::hypot(dx, dy);
            if (!(chord > 1e-15)) {
                if (!PickPointInQuad(a, quad)) return false;
                continue;
            }
            const double sweep_signed = 4.0 * std::atan(bulge);
            const double r_signed = chord * (1.0 + bulge * bulge) / (4.0 * bulge);
            const double h = chord * (1.0 - bulge * bulge) / (4.0 * bulge);
            const PickP2 center{(a.x + b.x) * 0.5 + (-dy / chord) * h,
                                (a.y + b.y) * 0.5 + (dx / chord) * h};
            const double r = std::abs(r_signed);
            if (!(r > 0.0) || !std::isfinite(r)) return false;
            const double start_angle = std::atan2(a.y - center.y, a.x - center.x);
            const double a0 = sweep_signed >= 0.0 ? start_angle : start_angle + sweep_signed;
            const double sweep = std::abs(sweep_signed);
            const PickArcParams p{center, PickP2{r, 0.0}, PickP2{0.0, r}, a0, sweep};
            if (!PickArcContainedInQuad(p, quad)) return false;
        }
        return true;
    }
    *modeled = false;
    return false;
}

[[nodiscard]] PickQuad PickLocalSelectionQuad(const BlockXform& inv, const Bounds& box) {
    const std::array<Point, 4> corners{
        Point{box.min_x, box.min_y, 0.0}, Point{box.max_x, box.min_y, 0.0},
        Point{box.max_x, box.max_y, 0.0}, Point{box.min_x, box.max_y, 0.0}};
    PickQuad quad{};
    for (int i = 0; i < 4; ++i) {
        const Point p = inv.Apply(corners[static_cast<std::size_t>(i)]);
        quad.p[static_cast<std::size_t>(i)] = PickP2{p.x, p.y};
    }
    return quad;
}

[[nodiscard]] bool PickSnapshotInfiniteSegment(const EntityInfo& e, PickP2* a, PickP2* b) {
    if (e.type != "Ray" && e.type != "XLine") return false;
    if (!std::isfinite(e.start.x) || !std::isfinite(e.start.y) ||
        !std::isfinite(e.end.x) || !std::isfinite(e.end.y))
        return false;
    if (!(std::hypot(e.end.x - e.start.x, e.end.y - e.start.y) > 1e-12)) return false;
    *a = PickP2{e.start.x, e.start.y};
    *b = PickP2{e.end.x, e.end.y};
    return true;
}

[[nodiscard]] bool PickInfiniteLineTouchesQuad(PickP2 base, PickP2 dir, bool is_ray,
                                               const PickQuad& quad) {
    if (!std::isfinite(base.x) || !std::isfinite(base.y) || !std::isfinite(dir.x) ||
        !std::isfinite(dir.y))
        return false;
    const double len = std::hypot(dir.x, dir.y);
    if (!(len > 1e-12)) return PickPointInQuad(base, quad);
    const PickP2 u{dir.x / len, dir.y / len};
    double area2 = 0.0;
    for (int i = 0; i < 4; ++i) {
        const PickP2& a = quad.p[i];
        const PickP2& b = quad.p[(i + 1) % 4];
        area2 += a.x * b.y - b.x * a.y;
    }
    if (!(std::abs(area2) > 1e-18) || !std::isfinite(area2)) return false;
    const double sign = area2 > 0.0 ? 1.0 : -1.0;
    double tmin = is_ray ? 0.0 : -std::numeric_limits<double>::infinity();
    double tmax = std::numeric_limits<double>::infinity();
    for (int i = 0; i < 4; ++i) {
        const PickP2& a = quad.p[i];
        const PickP2& b = quad.p[(i + 1) % 4];
        const double ex = b.x - a.x;
        const double ey = b.y - a.y;
        const double edge_len = std::hypot(ex, ey);
        if (!(edge_len > 1e-18) || !std::isfinite(edge_len)) continue;
        const double val0 = (ex * (base.y - a.y) - ey * (base.x - a.x)) / edge_len * sign;
        const double slope = (ex * u.y - ey * u.x) / edge_len * sign;
        const double eps = kPickTol * (1.0 + edge_len);
        if (std::abs(slope) <= 1e-18) {
            if (val0 < -eps) return false;
            continue;
        }
        const double t = (-eps - val0) / slope;
        if (slope > 0.0)
            tmin = std::max(tmin, t);
        else
            tmax = std::min(tmax, t);
        if (tmin > tmax) return false;
    }
    return tmin <= tmax;
}

[[nodiscard]] bool PickSnapshotPolylineTouchesQuad(const std::vector<Point>& vertices,
                                                   const std::vector<double>& bulges,
                                                   bool closed, const PickQuad& quad) {
    if (vertices.empty()) return false;
    if (vertices.size() == 1)
        return PickPointInQuad(PickP2{vertices[0].x, vertices[0].y}, quad);
    const std::size_t n = vertices.size();
    const std::size_t seg_count = closed ? n : n - 1;
    for (std::size_t i = 0; i < seg_count; ++i) {
        const Point& a = vertices[i];
        const Point& b = vertices[(i + 1) % n];
        if (!std::isfinite(a.x) || !std::isfinite(a.y) || !std::isfinite(b.x) ||
            !std::isfinite(b.y))
            continue;
        const double bulge = i < bulges.size() ? bulges[i] : 0.0;
        PickBulgeArc arc{};
        if (std::isfinite(bulge) && bulge != 0.0 &&
            PickBulgeArcFromSegment(a, b, bulge, &arc)) {
            if (PickCircleArcTouchesQuad(PickP2{arc.cx, arc.cy}, arc.r, arc.a0, arc.sweep,
                                         quad))
                return true;
            continue;
        }
        if (PickSegmentTouchesQuad(PickP2{a.x, a.y}, PickP2{b.x, b.y}, quad)) return true;
    }
    return false;
}

[[nodiscard]] bool PickSnapshotPolylineContainedInQuad(const std::vector<Point>& vertices,
                                                       const std::vector<double>& bulges,
                                                       bool closed, const PickQuad& quad) {
    if (vertices.empty()) return false;
    for (const Point& p : vertices) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y)) return false;
    }
    if (vertices.size() == 1)
        return PickPointInQuad(PickP2{vertices[0].x, vertices[0].y}, quad);
    const std::size_t n = vertices.size();
    const std::size_t seg_count = closed ? n : n - 1;
    for (std::size_t i = 0; i < seg_count; ++i) {
        const Point& a = vertices[i];
        const Point& b = vertices[(i + 1) % n];
        const double bulge = i < bulges.size() ? bulges[i] : 0.0;
        PickBulgeArc arc{};
        if (std::isfinite(bulge) && bulge != 0.0 &&
            PickBulgeArcFromSegment(a, b, bulge, &arc)) {

            const PickArcParams p{PickP2{arc.cx, arc.cy}, PickP2{arc.r, 0.0},
                                  PickP2{0.0, arc.r}, arc.a0, arc.sweep};
            if (!PickArcContainedInQuad(p, quad)) return false;
            continue;
        }

        if (!PickPointInQuad(PickP2{a.x, a.y}, quad) ||
            !PickPointInQuad(PickP2{b.x, b.y}, quad))
            return false;
    }
    return true;
}

constexpr double kPickDimEmFactorFallback = 1.3960631;

struct PickDimTextBox {
    PickP2 center{};
    double axis_x = 1.0;
    double axis_y = 0.0;
    double half_w = 0.0;
    double half_h = 0.0;
    bool valid = false;
};

struct PickDimGeometry {
    std::vector<std::pair<PickP2, PickP2>> segments;
    std::vector<std::array<PickP2, 3>> triangles;
    std::vector<PickP2> points;
    PickDimTextBox text{};
};

[[nodiscard]] double PickPointSegmentDistance(PickP2 p, PickP2 a, PickP2 b) {
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double len2 = dx * dx + dy * dy;
    double t = 0.0;
    if (len2 > 1e-24 && std::isfinite(len2)) {
        t = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / len2, 0.0, 1.0);
    }
    return std::hypot(p.x - (a.x + t * dx), p.y - (a.y + t * dy));
}

[[nodiscard]] bool PickPointInConvexPoly(const PickP2* pts, std::size_t n, PickP2 p) {
    if (pts == nullptr || n < 3) return false;
    double area2 = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const PickP2& a = pts[i];
        const PickP2& b = pts[(i + 1) % n];
        area2 += a.x * b.y - b.x * a.y;
    }
    if (!(std::abs(area2) > 1e-18) || !std::isfinite(area2)) return false;
    const double sign = area2 > 0.0 ? 1.0 : -1.0;
    for (std::size_t i = 0; i < n; ++i) {
        const PickP2& a = pts[i];
        const PickP2& b = pts[(i + 1) % n];
        const double eps = kPickTol * (1.0 + std::hypot(b.x - a.x, b.y - a.y));
        if (PickOrientDist(a, b, p) * sign < -eps) return false;
    }
    return true;
}

[[nodiscard]] bool PickPointInTriangle(PickP2 p, const std::array<PickP2, 3>& tri) {
    return PickPointInConvexPoly(tri.data(), 3, p);
}

[[nodiscard]] double PickDistToTextBox(PickP2 p, const PickDimTextBox& box) {
    const double dx = p.x - box.center.x;
    const double dy = p.y - box.center.y;
    const double u = dx * box.axis_x + dy * box.axis_y;
    const double v = -dx * box.axis_y + dy * box.axis_x;
    const double du = std::max(std::abs(u) - box.half_w, 0.0);
    const double dv = std::max(std::abs(v) - box.half_h, 0.0);
    return std::hypot(du, dv);
}

[[nodiscard]] std::array<PickP2, 4> PickTextBoxCorners(const PickDimTextBox& box) {
    const double ux = box.axis_x * box.half_w;
    const double uy = box.axis_y * box.half_w;
    const double vx = -box.axis_y * box.half_h;
    const double vy = box.axis_x * box.half_h;
    return {PickP2{box.center.x + ux + vx, box.center.y + uy + vy},
            PickP2{box.center.x - ux + vx, box.center.y - uy + vy},
            PickP2{box.center.x - ux - vx, box.center.y - uy - vy},
            PickP2{box.center.x + ux - vx, box.center.y + uy - vy}};
}

[[nodiscard]] bool BuildPickDimGeometry(const EntityInfo& e, PickDimGeometry* g) {
    const std::optional<DimensionPlan> plan = PlanDimension(e);
    if (!plan.has_value()) return false;
    for (const auto& seg : plan->lines) {
        if (!std::isfinite(seg.a.x) || !std::isfinite(seg.a.y) ||
            !std::isfinite(seg.b.x) || !std::isfinite(seg.b.y))
            continue;
        g->segments.emplace_back(PickP2{seg.a.x, seg.a.y}, PickP2{seg.b.x, seg.b.y});
    }
    for (const auto& ar : plan->arrows) {
        const auto ring = DimensionArrowRing(ar, plan->arrow_length);
        bool ok = true;
        for (const auto& v : ring) {
            if (!std::isfinite(v.x) || !std::isfinite(v.y)) {
                ok = false;
                break;
            }
        }
        if (!ok) continue;
        g->triangles.push_back({PickP2{ring[0].x, ring[0].y}, PickP2{ring[1].x, ring[1].y},
                                PickP2{ring[2].x, ring[2].y}});
    }
    const double th =
        (e.dim_text_height > 0.0 && std::isfinite(e.dim_text_height)) ? e.dim_text_height : 2.5;
    if (std::isfinite(plan->text_pos.x) && std::isfinite(plan->text_pos.y) &&
        std::isfinite(plan->text_rotation)) {
        const std::string render_text = DimensionRenderText(e);
        const double half_w =
            render_text.empty() ? 0.0 : DimensionTextHalfWidth(render_text, th);
        if (!render_text.empty() && half_w > 0.0 && std::isfinite(half_w)) {
            const double rot = plan->text_rotation;
            const double ux = std::cos(rot);
            const double uy = std::sin(rot);

            const double em_factor = dwg::rendering::ShxTextShapes::kEmFactor;
            const double lift =
                0.5 * ((em_factor > 0.0 ? em_factor : kPickDimEmFactorFallback) - 1.0) * th;

            const double back = lift + 0.1 * th;
            g->text.center = PickP2{plan->text_pos.x + uy * back, plan->text_pos.y - ux * back};
            g->text.axis_x = ux;
            g->text.axis_y = uy;
            g->text.half_w = half_w;
            g->text.half_h = 0.6 * th;
            g->text.valid = true;
        }
    }
    for (const auto& v : e.vertices) {
        if (!std::isfinite(v.x) || !std::isfinite(v.y)) continue;
        g->points.push_back(PickP2{v.x, v.y});
    }
    return true;
}

[[nodiscard]] bool PickConvexPolyTouchesQuad(const PickP2* pts, std::size_t n,
                                             const PickQuad& quad) {
    for (std::size_t i = 0; i < n; ++i) {
        if (PickPointInQuad(pts[i], quad)) return true;
    }
    for (int j = 0; j < 4; ++j) {
        if (PickPointInConvexPoly(pts, n, quad.p[static_cast<std::size_t>(j)])) return true;
    }
    for (std::size_t i = 0; i < n; ++i) {
        const PickP2 a = pts[i];
        const PickP2 b = pts[(i + 1) % n];
        for (int j = 0; j < 4; ++j) {
            if (PickSegmentsIntersect(a, b, quad.p[static_cast<std::size_t>(j)],
                                      quad.p[static_cast<std::size_t>((j + 1) % 4)]))
                return true;
        }
    }
    return false;
}

bool PickDimensionPointHit(const EntityInfo& e, double px, double py, double pz, double tolerance,
                           bool planar, bool* modeled) {
    if (modeled != nullptr) *modeled = false;
    if (!(tolerance >= 0.0) || !std::isfinite(tolerance)) return false;
    if (!std::isfinite(px) || !std::isfinite(py) || !std::isfinite(pz)) return false;
    PickDimGeometry g;
    if (!BuildPickDimGeometry(e, &g)) return false;
    if (modeled != nullptr) *modeled = true;
    if (!planar) {

        const double elev = std::isfinite(e.elevation) ? e.elevation : 0.0;
        if (std::abs(pz - elev) > tolerance) return false;
    }
    const PickP2 p{px, py};
    for (const auto& seg : g.segments) {
        if (PickPointSegmentDistance(p, seg.first, seg.second) <= tolerance) return true;
    }
    for (const auto& tri : g.triangles) {
        if (PickPointInTriangle(p, tri)) return true;
        for (std::size_t i = 0; i < 3; ++i) {
            if (PickPointSegmentDistance(p, tri[i], tri[(i + 1) % 3]) <= tolerance) return true;
        }
    }
    if (g.text.valid && PickDistToTextBox(p, g.text) <= tolerance) return true;
    for (const auto& v : g.points) {
        if (std::hypot(p.x - v.x, p.y - v.y) <= tolerance) return true;
    }
    return false;
}

bool PickDimensionContainedInQuad(const EntityInfo& e, const PickQuad& quad, bool* modeled) {
    if (modeled != nullptr) *modeled = false;
    PickDimGeometry g;
    if (!BuildPickDimGeometry(e, &g)) return false;
    if (modeled != nullptr) *modeled = true;
    bool any = false;
    for (const auto& seg : g.segments) {
        any = true;
        if (!PickPointInQuad(seg.first, quad) || !PickPointInQuad(seg.second, quad)) return false;
    }
    for (const auto& tri : g.triangles) {
        any = true;
        for (const PickP2& v : tri) {
            if (!PickPointInQuad(v, quad)) return false;
        }
    }
    if (g.text.valid) {
        any = true;
        const auto corners = PickTextBoxCorners(g.text);
        for (const PickP2& c : corners) {
            if (!PickPointInQuad(c, quad)) return false;
        }
    }
    for (const PickP2& v : g.points) {
        any = true;
        if (!PickPointInQuad(v, quad)) return false;
    }
    return any;
}

bool PickDimensionTouchesQuad(const EntityInfo& e, const PickQuad& quad, bool* modeled) {
    if (modeled != nullptr) *modeled = false;
    PickDimGeometry g;
    if (!BuildPickDimGeometry(e, &g)) return false;
    if (modeled != nullptr) *modeled = true;
    for (const auto& seg : g.segments) {
        if (PickSegmentTouchesQuad(seg.first, seg.second, quad)) return true;
    }
    for (const auto& tri : g.triangles) {
        if (PickConvexPolyTouchesQuad(tri.data(), 3, quad)) return true;
    }
    if (g.text.valid) {
        const auto corners = PickTextBoxCorners(g.text);
        if (PickConvexPolyTouchesQuad(corners.data(), 4, quad)) return true;
    }
    for (const PickP2& v : g.points) {
        if (PickPointInQuad(v, quad)) return true;
    }
    return false;
}

}

std::vector<std::uint64_t> Editor::PickBoxWorld(
    std::span<const EntityInfo> world_entities,
    std::span<const BlockXform> world_xforms, const Bounds& box,
    PickBoxMode mode) const {
    std::vector<std::uint64_t> hits;
    const std::size_t n = std::min(world_entities.size(), world_xforms.size());
    hits.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        const EntityInfo& e = world_entities[i];
        if (e.is_erased || e.invisible) continue;
        const dwg::core::Entity* core_e = impl_->db.impl_->document.FindEntity(e.handle);
        if (core_e == nullptr) continue;

        if (const auto* infinite =
                dynamic_cast<const dwg::core::InfiniteLineBase*>(core_e)) {
            const bool is_ray = core_e->Type() == dwg::core::EntityType::kRay;
            if (mode == PickBoxMode::kWindow) {
                if (!is_ray) continue;
                PickP2 seg_a{};
                PickP2 seg_b{};
                if (!PickSnapshotInfiniteSegment(e, &seg_a, &seg_b)) continue;
                const std::optional<BlockXform> inv_w = world_xforms[i].Inverse();
                if (!inv_w.has_value()) continue;
                const PickQuad local_quad = PickLocalSelectionQuad(*inv_w, box);
                if (PickPointInQuad(seg_a, local_quad) && PickPointInQuad(seg_b, local_quad))
                    hits.push_back(e.handle);
                continue;
            }
            const std::optional<BlockXform> inv = world_xforms[i].Inverse();
            if (!inv.has_value()) continue;
            const PickQuad local_quad = PickLocalSelectionQuad(*inv, box);
            const Vec3 base = infinite->Point();
            const Vec3 dir = infinite->Direction();
            if (PickInfiniteLineTouchesQuad(PickP2{base.x, base.y},
                                            PickP2{dir.x, dir.y}, is_ray, local_quad))
                hits.push_back(e.handle);
            continue;
        }
        const bool snapshot_poly = IsVertexPolylineType(e.type) && !e.vertices.empty();

        if (e.type == "Dimension") {
            const std::optional<BlockXform> inv_dim = world_xforms[i].Inverse();
            if (inv_dim.has_value()) {
                const PickQuad dim_quad = PickLocalSelectionQuad(*inv_dim, box);
                bool dim_modeled = false;
                const bool dim_hit =
                    mode == PickBoxMode::kWindow
                        ? PickDimensionContainedInQuad(e, dim_quad, &dim_modeled)
                        : PickDimensionTouchesQuad(e, dim_quad, &dim_modeled);
                if (dim_modeled) {
                    if (dim_hit) hits.push_back(e.handle);
                    continue;
                }
            }
        }
        dwg::core::Box3 local = core_e->Bounds();
        if (snapshot_poly) {

            local = dwg::core::Box3{};
            const Bounds ext = e.Extents();
            if (ext.valid) {
                local.Add(Vec3{ext.min_x, ext.min_y, ext.min_z});
                local.Add(Vec3{ext.max_x, ext.max_y, ext.max_z});
            }
        }
        if (!local.IsValid()) continue;

        const BlockXform& xf = world_xforms[i];
        double min_x = 0.0;
        double min_y = 0.0;
        double max_x = 0.0;
        double max_y = 0.0;
        for (int c = 0; c < 4; ++c) {
            const Point p = xf.Apply(Point{c == 1 || c == 2 ? local.MaxX() : local.MinX(),
                                           c >= 2 ? local.MaxY() : local.MinY(), 0.0});
            if (c == 0) {
                min_x = max_x = p.x;
                min_y = max_y = p.y;
            } else {
                min_x = std::min(min_x, p.x);
                max_x = std::max(max_x, p.x);
                min_y = std::min(min_y, p.y);
                max_y = std::max(max_y, p.y);
            }
        }
        const bool inside = min_x >= box.min_x && max_x <= box.max_x &&
                            min_y >= box.min_y && max_y <= box.max_y;
        const bool bbox_intersects = min_x <= box.max_x && max_x >= box.min_x &&
                                     min_y <= box.max_y && max_y >= box.min_y;
        if (mode == PickBoxMode::kWindow) {
            if (inside) {
                hits.push_back(e.handle);
                continue;
            }

            const std::optional<BlockXform> inv_w = xf.Inverse();
            if (!inv_w.has_value()) continue;
            const PickQuad local_quad = PickLocalSelectionQuad(*inv_w, box);
            bool modeled = false;
            bool contained = false;
            if (snapshot_poly) {
                modeled = true;
                contained = PickSnapshotPolylineContainedInQuad(e.vertices, e.bulges, e.closed,
                                                                local_quad);
            } else {
                contained = PickWindowGeometryContained(*core_e, local_quad, &modeled);
            }
            if (modeled && contained) hits.push_back(e.handle);
            continue;
        }
        if (!bbox_intersects) continue;
        if (inside) {
            hits.push_back(e.handle);
            continue;
        }
        const std::optional<BlockXform> inv = xf.Inverse();
        if (!inv.has_value()) {

            hits.push_back(e.handle);
            continue;
        }
        const PickQuad local_quad = PickLocalSelectionQuad(*inv, box);
        bool modeled = false;
        bool exact_hit = false;
        if (snapshot_poly) {
            modeled = true;
            exact_hit = PickSnapshotPolylineTouchesQuad(e.vertices, e.bulges, e.closed, local_quad);
        } else {
            exact_hit = PickCrossingGeometryHit(*core_e, local_quad, &modeled);
        }
        if (!modeled || exact_hit) hits.push_back(e.handle);
    }
    return hits;
}

namespace {

struct SymbolNameIndex {
    std::unordered_map<std::uint64_t, std::string> layer_names;
    std::unordered_map<std::uint64_t, std::string> ltype_names;
    std::unordered_map<std::uint64_t, std::string> style_names;
    std::unordered_map<std::uint64_t, std::string> mleader_style_names;
    std::unordered_map<std::uint64_t, std::uint64_t> mleader_style_arrow_handles;
    std::unordered_map<std::uint64_t, std::string> block_names;
    std::unordered_map<std::string, std::uint64_t> layer_by_name;
    std::unordered_map<std::string, std::uint64_t> ltype_by_name;
};

[[nodiscard]] SymbolNameIndex BuildSymbolNameIndex(const dwg::core::Document& doc) {
    SymbolNameIndex idx;
    for (const auto& t : doc.TableObjects()) {
        if (!t) continue;
        if (const auto* layer = dynamic_cast<const dwg::core::LayerRecordObject*>(t.get())) {
            const std::string& name = layer->Name();
            if (name.empty()) continue;
            idx.layer_names.emplace(layer->HandleId(), name);
            idx.layer_by_name.emplace(name, layer->HandleId());
            continue;
        }
        if (const auto* ltype = dynamic_cast<const dwg::core::LtypeRecordObject*>(t.get())) {
            const std::string& name = ltype->Name();
            if (name.empty()) continue;
            idx.ltype_names.emplace(ltype->HandleId(), name);
            idx.ltype_by_name.emplace(name, ltype->HandleId());
            continue;
        }
        if (const auto* style = dynamic_cast<const dwg::core::StyleRecordObject*>(t.get())) {
            const std::string& name = style->Name();
            if (name.empty()) continue;
            idx.style_names.emplace(style->HandleId(), name);
            continue;
        }
        if (const auto* block = dynamic_cast<const dwg::core::BlockHeaderObject*>(t.get())) {
            const std::string& name = block->Name();
            if (name.empty()) continue;
            idx.block_names.emplace(block->HandleId(), name);
        }
    }

    idx.mleader_style_names =
        dwg::api::CollectCompanionStyleNames(doc.CompanionObjects()).mleader_styles;

    for (const auto& c : doc.CompanionObjects()) {
        if (!c) continue;
        if (const auto* style = dynamic_cast<const dwg::core::MLeaderStyleObject*>(c.get()))
            idx.mleader_style_arrow_handles.emplace(style->HandleId(), style->ArrowHeadHandle());
    }
    return idx;
}

[[nodiscard]] std::string LinetypeDisplay(std::uint8_t flags, std::uint64_t handle,
                                          const SymbolNameIndex& idx) {
    if (flags == 1) return "ByBlock";
    if (flags == 2) return "Continuous";
    if (flags != 3) return "ByLayer";
    const auto it = idx.ltype_names.find(handle);

    return it != idx.ltype_names.end() ? it->second : std::string("(显式线型)");
}

[[nodiscard]] std::string LayerNameOf(std::uint64_t handle, const SymbolNameIndex& idx) {
    if (handle == 0) return "0";
    const auto it = idx.layer_names.find(handle);
    return it != idx.layer_names.end() ? it->second : std::string("(未解出)");
}

[[nodiscard]] const char* ArrowheadLabelOrNull(const std::string& block_name) {
    std::string key = block_name;
    if (!key.empty() && key.front() == '_') key.erase(key.begin());
    struct Entry {
        const char* key;
        const char* label;
    };
    static constexpr Entry kEntries[] = {
        {"ClosedFilled", "实心闭合"},      {"ClosedBlank", "空心闭合"},
        {"Closed", "闭合"},                {"Dot", "点"},
        {"DotSmall", "小点"},              {"DotBlank", "空心点"},
        {"SmallDot", "小点"},              {"Open", "空心"},
        {"Open90", "90° 空心"},            {"Open30", "30° 空心"},
        {"Origin", "原点"},                {"Origin2", "原点2"},
        {"None", "无"},                    {"ArchTick", "建筑标记"},
        {"Oblique", "倾斜"},               {"BoxFilled", "实心框"},
        {"BoxBlank", "空心框"},            {"DatumFilled", "实心基准三角形"},
        {"DatumBlank", "空心基准三角形"},  {"Integral", "完整"},
        {"Center", "圆心"},
    };
    for (const auto& entry : kEntries)
        if (key == entry.key) return entry.label;
    return nullptr;
}

[[nodiscard]] std::string ArrowheadLabel(const std::string& block_name) {
    const char* label = ArrowheadLabelOrNull(block_name);
    return label != nullptr ? std::string(label) : block_name;
}

[[nodiscard]] bool IsArrowheadBlockName(const std::string& block_name) {
    return ArrowheadLabelOrNull(block_name) != nullptr;
}

[[nodiscard]] std::string ColorDisplay(const dwg::core::EntityProperties& props) {
    if (props.HasTrueColor() && (props.TrueColor() >> 24) == 0xC2u) {
        char buf[32] = {};
        std::snprintf(buf, sizeof buf, "真彩 #%06X",
                      static_cast<unsigned>(props.TrueColor() & 0xFFFFFFu));
        return buf;
    }
    const std::uint16_t aci = props.ColorIndex();
    if (aci == 0) return "ByBlock";
    if (aci == 256) return "ByLayer";
    return std::to_string(aci);
}

[[nodiscard]] std::string LineweightDisplay(std::int16_t raw) {
    switch (raw) {
        case 29: return "ByLayer";
        case 30: return "ByBlock";
        case 31: return "Default";
        default: break;
    }
    const int hundredths = dwg::rendering::Lineweight::HundredthsMm(raw);
    if (hundredths < 0) return std::to_string(raw);
    char buf[32] = {};
    std::snprintf(buf, sizeof buf, "%.2f mm", static_cast<double>(hundredths) / 100.0);
    return buf;
}

}

std::vector<PropertyItem> Editor::Properties(std::uint64_t handle) const {
    std::vector<PropertyItem> rows;
    const auto* entity = impl_->db.impl_->document.FindEntity(handle);
    if (!entity) return rows;

    const auto idx = BuildSymbolNameIndex(impl_->db.impl_->document);
    const auto& props = entity->Properties();

    namespace cs = common_slot;
    rows.push_back(PropertyItem{cs::kGroup, cs::kColor, ColorDisplay(props), false,
                                PropertyKind::Enum});
    rows.push_back(PropertyItem{cs::kGroup, cs::kLayer,
                                LayerNameOf(entity->LayerHandle(), idx), false,
                                PropertyKind::Enum});
    rows.push_back(PropertyItem{cs::kGroup, cs::kLinetype,
                                LinetypeDisplay(props.LtypeFlags(), entity->LtypeHandle(), idx),
                                false, PropertyKind::Enum});
    rows.push_back(PropertyItem{cs::kGroup, cs::kLinetypeScale,
                                dwg::core::edit::FormatNumber(props.LinetypeScale()), false,
                                PropertyKind::Number});
    rows.push_back(PropertyItem{cs::kGroup, cs::kLineWeight,
                                LineweightDisplay(props.LineWeightRaw()), false,
                                PropertyKind::Enum});
    rows.push_back(PropertyItem{cs::kGroup, cs::kVisible,
                                props.Invisible() ? "不可见" : "可见", false,
                                PropertyKind::Enum});

    if (entity->Type() == dwg::core::EntityType::kRay ||
        entity->Type() == dwg::core::EntityType::kXLine) {
        if (const auto* inf = dynamic_cast<const dwg::core::InfiniteLineBase*>(entity)) {
            rows.clear();
            const auto number = [](double v) {
                return dwg::core::edit::FormatNumber(v);
            };
            rows.push_back(PropertyItem{cs::kGroup, cs::kColor, ColorDisplay(props), false,
                                        PropertyKind::Enum});
            rows.push_back(PropertyItem{cs::kGroup, cs::kLayer,
                                        LayerNameOf(entity->LayerHandle(), idx), false,
                                        PropertyKind::Enum});
            rows.push_back(PropertyItem{cs::kGroup, cs::kLinetype,
                                        LinetypeDisplay(props.LtypeFlags(),
                                                        entity->LtypeHandle(), idx),
                                        false, PropertyKind::Enum});
            rows.push_back(PropertyItem{cs::kGroup, cs::kLinetypeScale,
                                        number(props.LinetypeScale()), false,
                                        PropertyKind::Number});
            rows.push_back(PropertyItem{cs::kGroup, "打印样式", "ByColor", true,
                                        PropertyKind::Enum});
            rows.push_back(PropertyItem{cs::kGroup, cs::kLineWeight,
                                        LineweightDisplay(props.LineWeightRaw()), false,
                                        PropertyKind::Enum});
            rows.push_back(PropertyItem{cs::kGroup, "透明度", "ByLayer", true,
                                        PropertyKind::Enum});
            rows.push_back(PropertyItem{cs::kGroup, "超链接", "", true,
                                        PropertyKind::Text});

            const auto p = inf->Point();
            auto d = inf->Direction();
            const double len = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
            if (len > 1e-12 && std::isfinite(len)) {
                d.x /= len;
                d.y /= len;
                d.z /= len;
            }
            const double sx = p.x + d.x;
            const double sy = p.y + d.y;
            const double sz = p.z + d.z;
            constexpr const char* kGeom = "几何图形";
            rows.push_back(PropertyItem{kGeom, "base.x", number(p.x), false,
                                        PropertyKind::Number});
            rows.push_back(PropertyItem{kGeom, "base.y", number(p.y), false,
                                        PropertyKind::Number});
            rows.push_back(PropertyItem{kGeom, "base.z", number(p.z), false,
                                        PropertyKind::Number});
            rows.push_back(PropertyItem{kGeom, "second.x", number(sx), false,
                                        PropertyKind::Number});
            rows.push_back(PropertyItem{kGeom, "second.y", number(sy), false,
                                        PropertyKind::Number});
            rows.push_back(PropertyItem{kGeom, "second.z", number(sz), false,
                                        PropertyKind::Number});
            rows.push_back(PropertyItem{kGeom, "dir.x", number(d.x), true,
                                        PropertyKind::Number});
            rows.push_back(PropertyItem{kGeom, "dir.y", number(d.y), true,
                                        PropertyKind::Number});
            rows.push_back(PropertyItem{kGeom, "dir.z", number(d.z), true,
                                        PropertyKind::Number});
            return rows;
        }
    }

    if (entity->Type() == dwg::core::EntityType::kWipeout) {
        if (const auto* w = dynamic_cast<const dwg::core::Wipeout*>(entity)) {
            rows.clear();
            const auto number = [](double v) {
                return dwg::core::edit::FormatNumber(v);
            };
            const auto yes_no = [](bool b) { return std::string(b ? "是" : "否"); };
            constexpr const char* kAdjust = "图像调整";
            constexpr const char* kGeom = "几何图形";
            constexpr const char* kMisc = "其他";

            rows.push_back(PropertyItem{cs::kGroup, cs::kColor, ColorDisplay(props), false,
                                        PropertyKind::Enum});
            rows.push_back(PropertyItem{cs::kGroup, cs::kLayer,
                                        LayerNameOf(entity->LayerHandle(), idx), false,
                                        PropertyKind::Enum});
            rows.push_back(PropertyItem{cs::kGroup, cs::kLinetype,
                                        LinetypeDisplay(props.LtypeFlags(),
                                                        entity->LtypeHandle(), idx),
                                        false, PropertyKind::Enum});
            rows.push_back(PropertyItem{cs::kGroup, cs::kLinetypeScale,
                                        number(props.LinetypeScale()), false,
                                        PropertyKind::Number});
            rows.push_back(PropertyItem{cs::kGroup, "打印样式", "ByColor", true,
                                        PropertyKind::Enum});
            rows.push_back(PropertyItem{cs::kGroup, cs::kLineWeight,
                                        LineweightDisplay(props.LineWeightRaw()), false,
                                        PropertyKind::Enum});
            rows.push_back(PropertyItem{cs::kGroup, "透明度", "ByLayer", true,
                                        PropertyKind::Enum});
            rows.push_back(PropertyItem{cs::kGroup, "超链接", "", true,
                                        PropertyKind::Text});

            rows.push_back(PropertyItem{kAdjust, "brightness",
                                        number(static_cast<double>(w->Brightness())),
                                        false, PropertyKind::Number});
            rows.push_back(PropertyItem{kAdjust, "contrast",
                                        number(static_cast<double>(w->Contrast())),
                                        false, PropertyKind::Number});
            rows.push_back(PropertyItem{kAdjust, "fade",
                                        number(static_cast<double>(w->Fade())),
                                        false, PropertyKind::Number});

            const Vec3 ip = w->InsertPoint();
            const Vec3 u = w->UVector();
            const Vec3 v = w->VVector();
            const double geom_w = std::hypot(u.x, u.y) * w->ImageWidth();
            const double geom_h = std::hypot(v.x, v.y) * w->ImageHeight();
            const double rotation =
                (std::hypot(u.x, u.y) > 1e-12) ? std::atan2(u.y, u.x) : 0.0;
            rows.push_back(PropertyItem{kGeom, "position.x", number(ip.x), false,
                                        PropertyKind::Number});
            rows.push_back(PropertyItem{kGeom, "position.y", number(ip.y), false,
                                        PropertyKind::Number});
            rows.push_back(PropertyItem{kGeom, "position.z", number(ip.z), false,
                                        PropertyKind::Number});
            PropertyItem rotation_item{kGeom, "rotation", number(rotation), false,
                                       PropertyKind::Number};
            rotation_item.degrees = true;
            rows.push_back(std::move(rotation_item));
            rows.push_back(PropertyItem{kGeom, "geomWidth", number(geom_w), false,
                                        PropertyKind::Number});
            rows.push_back(PropertyItem{kGeom, "geomHeight", number(geom_h), false,
                                        PropertyKind::Number});
            rows.push_back(PropertyItem{kGeom, "scale", number(w->ImageWidth()), false,
                                        PropertyKind::Number});

            const std::int16_t dp = w->DisplayProps();
            rows.push_back(PropertyItem{kMisc, "showImage", yes_no((dp & 0x1) != 0),
                                        false, PropertyKind::Bool});
            rows.push_back(PropertyItem{kMisc, "clipping", yes_no(w->Clipping()), false,
                                        PropertyKind::Bool});
            rows.push_back(PropertyItem{kMisc, "backgroundTransparent",
                                        yes_no((dp & 0x8) != 0), false,
                                        PropertyKind::Bool});
            return rows;
        }
    }

    if (entity->Type() == dwg::core::EntityType::kPolyline3d) {
        if (const auto* p = dynamic_cast<const dwg::core::Polyline3d*>(entity)) {
            rows.clear();
            const auto number = [](double v) {
                return dwg::core::edit::FormatNumber(v);
            };
            constexpr const char* kEffect = "三维效果";
            constexpr const char* kGeom = "几何图形";
            constexpr const char* kMisc = "其他";

            rows.push_back(PropertyItem{cs::kGroup, cs::kColor, ColorDisplay(props), false,
                                        PropertyKind::Enum});
            rows.push_back(PropertyItem{cs::kGroup, cs::kLayer,
                                        LayerNameOf(entity->LayerHandle(), idx), false,
                                        PropertyKind::Enum});
            rows.push_back(PropertyItem{cs::kGroup, cs::kLinetype,
                                        LinetypeDisplay(props.LtypeFlags(),
                                                        entity->LtypeHandle(), idx),
                                        false, PropertyKind::Enum});
            rows.push_back(PropertyItem{cs::kGroup, cs::kLinetypeScale,
                                        number(props.LinetypeScale()), false,
                                        PropertyKind::Number});
            rows.push_back(PropertyItem{cs::kGroup, "打印样式", "ByColor", true,
                                        PropertyKind::Enum});
            rows.push_back(PropertyItem{cs::kGroup, cs::kLineWeight,
                                        LineweightDisplay(props.LineWeightRaw()), false,
                                        PropertyKind::Enum});
            rows.push_back(PropertyItem{cs::kGroup, "透明度", "ByLayer", true,
                                        PropertyKind::Enum});
            rows.push_back(PropertyItem{cs::kGroup, "超链接", "", true,
                                        PropertyKind::Text});

            rows.push_back(PropertyItem{kEffect, "material", "ByLayer", true,
                                        PropertyKind::Enum});

            std::vector<Vec3> verts;
            for (const auto& e : impl_->db.impl_->document.Entities()) {
                if (!e) continue;
                if (const auto* v = dynamic_cast<const dwg::core::Vertex3d*>(e.get())) {
                    if (v->OwnerHandle() == handle) verts.push_back(v->Position());
                }
            }
            const Vec3 first = verts.empty() ? Vec3{} : verts.front();
            double length = 0.0;
            if (verts.size() >= 2) {
                for (std::size_t i = 1; i < verts.size(); ++i) {
                    const double dx = verts[i].x - verts[i - 1].x;
                    const double dy = verts[i].y - verts[i - 1].y;
                    const double dz = verts[i].z - verts[i - 1].z;
                    length += std::sqrt(dx * dx + dy * dy + dz * dz);
                }
                if ((p->Flag() & 0x01U) != 0) {
                    const double dx = verts.front().x - verts.back().x;
                    const double dy = verts.front().y - verts.back().y;
                    const double dz = verts.front().z - verts.back().z;
                    length += std::sqrt(dx * dx + dy * dy + dz * dz);
                }
            }
            rows.push_back(PropertyItem{kGeom, "currentVertex", "1", true,
                                        PropertyKind::Number});
            rows.push_back(PropertyItem{kGeom, "vertex.x", number(first.x), false,
                                        PropertyKind::Number});
            rows.push_back(PropertyItem{kGeom, "vertex.y", number(first.y), false,
                                        PropertyKind::Number});
            rows.push_back(PropertyItem{kGeom, "vertex.z", number(first.z), false,
                                        PropertyKind::Number});
            rows.push_back(PropertyItem{kGeom, "length", number(length), true,
                                        PropertyKind::Number});

            std::string fit_label = "无";
            switch (p->CurveType()) {
                case 5: fit_label = "二次 B 样条"; break;
                case 6: fit_label = "三次 B 样条"; break;
                case 8: fit_label = "Bezier"; break;
                default: fit_label = "无"; break;
            }
            PropertyItem fit{kMisc, "curveType", fit_label, false, PropertyKind::Enum};
            fit.choices = {{"0", "无"}, {"5", "二次 B 样条"},
                           {"6", "三次 B 样条"}, {"8", "Bezier"}};
            rows.push_back(std::move(fit));
            const bool closed = (p->Flag() & 0x01U) != 0;
            rows.push_back(PropertyItem{kMisc, "closed", closed ? "是" : "否",
                                        false, PropertyKind::Bool});
            return rows;
        }
    }

    if (entity->Type() == dwg::core::EntityType::kMLeader) {
        if (const auto* m = dynamic_cast<const dwg::core::MLeader*>(entity)) {
            rows.clear();
            const auto number = [](double v) {
                return dwg::core::edit::FormatNumber(v);
            };
            const auto yes_no = [](bool b) { return std::string(b ? "是" : "否"); };
            const auto fixed4 = [](double v) {
                if (!std::isfinite(v)) return std::string("0");
                char buf[64] = {};
                std::snprintf(buf, sizeof buf, "%.4f", v);
                std::string s(buf);
                if (s.find('.') != std::string::npos) {
                    while (!s.empty() && s.back() == '0') s.pop_back();
                    if (!s.empty() && s.back() == '.') s.pop_back();
                }
                return s == "-0" ? std::string("0") : s;
            };
            const auto color_text = [](const std::optional<dwg::core::MLeaderColor>& c) {
                if (!c.has_value()) return std::string("ByLayer");
                if (c->index == 0) return std::string("ByBlock");
                if (c->index == 256) return std::string("ByLayer");
                if (c->index > 0 && c->index < 256)
                    return std::string("颜色 ") + std::to_string(c->index);
                return std::string("ByLayer");
            };

            const auto mleader_color_choices = [] {
                std::vector<PropertyItem::Choice> out;
                out.reserve(257);
                out.push_back({"256", "ByLayer"});
                out.push_back({"0", "ByBlock"});
                static const char* const kBase[] = {
                    "红", "黄", "绿", "青", "蓝", "品红", "白", "深灰", "浅灰"};
                for (int aci = 1; aci <= 255; ++aci) {
                    const std::string value = std::to_string(aci);
                    if (aci <= 9) {
                        out.push_back({value, kBase[aci - 1]});
                    } else if (aci >= 250) {
                        out.push_back({value, "灰 " + value});
                    } else {
                        out.push_back({value, ""});
                    }
                }
                return out;
            }();
            const auto lineweight_text = [](std::int64_t raw) {
                if (raw == -2) return std::string("ByBlock");
                if (raw == -1) return std::string("ByLayer");
                if (raw <= -3) return std::string("Default");
                return std::to_string(raw);
            };
            const auto leader_type_label = [](std::int64_t t) {
                switch (t) {
                    case 0: return std::string("无");
                    case 1: return std::string("直线");
                    case 2: return std::string("折线");
                    case 3: return std::string("样条");
                    default: return std::to_string(t);
                }
            };
            const auto align_label = [](std::int64_t a) {
                if (a == 2 || a == 5 || a == 8) return std::string("中");
                if (a == 3 || a == 6 || a == 9) return std::string("右");
                return std::string("左");
            };
            const auto angle_label = [](std::int64_t a) {
                switch (a) {
                    case 0: return std::string("水平");
                    case 1: return std::string("随样式");
                    case 2: return std::string("始终向右");
                    default: return std::to_string(a);
                }
            };
            const auto spacing_style_label = [](std::int64_t s) {
                return s == 2 ? std::string("固定") : std::string("至少");
            };
            const auto connection_type_label = [](std::int64_t s) {
                if (s == 0) return std::string("水平");
                if (s == 1) return std::string("垂直");
                return std::to_string(s);
            };
            const auto attach_label = [](std::int64_t a) {

                switch (a) {
                    case 0: return std::string("第一行顶部");
                    case 1: return std::string("第一行中间");
                    case 2: return std::string("文字中间");
                    case 3: return std::string("最后一行中间");
                    case 4: return std::string("最后一行底部");
                    case 5: return std::string("最后一行加下划线");
                    case 6: return std::string("第一行底部");
                    case 7: return std::string("第一行加下划线");
                    case 8: return std::string("所有文字加下划线");
                    default: return std::to_string(a);
                }
            };
            const auto style_name_of = [&](bool content) {
                const auto info = impl_->db.FindEntity(handle);
                if (info.has_value()) {
                    const std::string& n = content ? info->mleader_content_style_name
                                                   : info->mleader_style_name;
                    if (!n.empty()) return n;
                }
                return std::string("Standard");
            };
            std::string line_type_name;
            if (const auto it = idx.ltype_names.find(m->LineLtypeHandle());
                it != idx.ltype_names.end() && !it->second.empty()) {
                line_type_name = it->second;
            } else {
                const auto info = impl_->db.FindEntity(handle);
                if (info.has_value() && !info->mleader_line_type_name.empty())
                    line_type_name = info->mleader_line_type_name;
                else
                    line_type_name = "ByBlock";
            }

            std::vector<PropertyItem::Choice> line_type_choices;
            line_type_choices.reserve(idx.ltype_names.size() + 1);
            for (const auto& [ltype_handle, ltype_name] : idx.ltype_names) {
                if (ltype_name.empty()) continue;
                line_type_choices.push_back(PropertyItem::Choice{
                    std::to_string(ltype_handle), ltype_name});
            }

            if (m->LineLtypeHandle() != 0 &&
                idx.ltype_names.find(m->LineLtypeHandle()) == idx.ltype_names.end() &&
                !line_type_name.empty()) {
                line_type_choices.push_back(PropertyItem::Choice{
                    std::to_string(m->LineLtypeHandle()), line_type_name});
            }
            std::sort(line_type_choices.begin(), line_type_choices.end(),
                      [](const PropertyItem::Choice& a, const PropertyItem::Choice& b) {
                          if (a.label != b.label) return a.label < b.label;
                          return a.value < b.value;
                      });

            std::string content_style_name = style_name_of(true);
            if (const auto it = idx.style_names.find(m->ContentStyleHandle());
                it != idx.style_names.end() && !it->second.empty()) {
                content_style_name = it->second;
            }
            std::vector<PropertyItem::Choice> content_style_choices;
            content_style_choices.reserve(idx.style_names.size() + 1);
            for (const auto& [style_handle, style_name] : idx.style_names) {
                if (style_name.empty()) continue;
                content_style_choices.push_back(PropertyItem::Choice{
                    std::to_string(style_handle), style_name});
            }
            if (m->ContentStyleHandle() != 0 &&
                idx.style_names.find(m->ContentStyleHandle()) == idx.style_names.end() &&
                !content_style_name.empty()) {
                content_style_choices.push_back(PropertyItem::Choice{
                    std::to_string(m->ContentStyleHandle()), content_style_name});
            }
            std::sort(content_style_choices.begin(), content_style_choices.end(),
                      [](const PropertyItem::Choice& a, const PropertyItem::Choice& b) {
                          if (a.label != b.label) return a.label < b.label;
                          return a.value < b.value;
                      });

            std::string mleader_style_name = style_name_of(false);
            if (const auto it = idx.mleader_style_names.find(m->MLeaderStyleHandle());
                it != idx.mleader_style_names.end() && !it->second.empty()) {
                mleader_style_name = it->second;
            }
            std::vector<PropertyItem::Choice> mleader_style_choices;
            mleader_style_choices.reserve(idx.mleader_style_names.size() + 1);
            for (const auto& [style_handle, style_name] : idx.mleader_style_names) {
                if (style_name.empty()) continue;
                mleader_style_choices.push_back(PropertyItem::Choice{
                    std::to_string(style_handle), style_name});
            }

            if (m->MLeaderStyleHandle() != 0 &&
                idx.mleader_style_names.find(m->MLeaderStyleHandle()) ==
                    idx.mleader_style_names.end() &&
                !mleader_style_name.empty()) {
                mleader_style_choices.push_back(PropertyItem::Choice{
                    std::to_string(m->MLeaderStyleHandle()), mleader_style_name});
            }
            std::sort(mleader_style_choices.begin(), mleader_style_choices.end(),
                      [](const PropertyItem::Choice& a, const PropertyItem::Choice& b) {
                          if (a.label != b.label) return a.label < b.label;
                          return a.value < b.value;
                      });

            const auto ArrowDisplayName = [&](std::uint64_t handle) -> std::string {
                if (handle == 0) return "实心闭合";
                const auto it = idx.block_names.find(handle);
                return it != idx.block_names.end()
                           ? ArrowheadLabel(it->second)
                           : std::string("(箭头块未解出)");
            };
            std::uint64_t style_arrow_handle = 0;
            if (const auto sit = idx.mleader_style_arrow_handles.find(m->MLeaderStyleHandle());
                sit != idx.mleader_style_arrow_handles.end()) {
                style_arrow_handle = sit->second;
            }
            const std::string style_arrow_name = ArrowDisplayName(style_arrow_handle);
            const std::string arrow_name =
                m->ArrowHandle() != 0 ? ArrowDisplayName(m->ArrowHandle()) : style_arrow_name;
            std::vector<PropertyItem::Choice> arrow_choices;
            arrow_choices.push_back(PropertyItem::Choice{"0", style_arrow_name});
            for (const auto& [block_handle, block_name] : idx.block_names) {
                if (!IsArrowheadBlockName(block_name)) continue;
                arrow_choices.push_back(PropertyItem::Choice{
                    std::to_string(block_handle), ArrowheadLabel(block_name)});
            }

            if (m->ArrowHandle() != 0 &&
                std::none_of(arrow_choices.begin(), arrow_choices.end(),
                             [&](const PropertyItem::Choice& c) {
                                 return c.value == std::to_string(m->ArrowHandle());
                             }) &&
                !arrow_name.empty()) {
                arrow_choices.push_back(PropertyItem::Choice{
                    std::to_string(m->ArrowHandle()), arrow_name});
            }
            std::sort(arrow_choices.begin(), arrow_choices.end(),
                      [](const PropertyItem::Choice& a, const PropertyItem::Choice& b) {
                          if (a.label != b.label) return a.label < b.label;
                          return a.value < b.value;
                      });

            constexpr const char* kMisc = "其他";
            constexpr const char* kLead = "引线";
            constexpr const char* kText = "文字";

            rows.push_back(PropertyItem{cs::kGroup, cs::kColor, ColorDisplay(props), false,
                                        PropertyKind::Enum});
            rows.push_back(PropertyItem{cs::kGroup, cs::kLayer,
                                        LayerNameOf(entity->LayerHandle(), idx), false,
                                        PropertyKind::Enum});
            rows.push_back(PropertyItem{cs::kGroup, cs::kLinetype,
                                        LinetypeDisplay(props.LtypeFlags(),
                                                        entity->LtypeHandle(), idx),
                                        false, PropertyKind::Enum});
            rows.push_back(PropertyItem{cs::kGroup, cs::kLinetypeScale,
                                        number(props.LinetypeScale()), false,
                                        PropertyKind::Number});
            rows.push_back(PropertyItem{cs::kGroup, "打印样式", "ByColor", true,
                                        PropertyKind::Enum});
            rows.push_back(PropertyItem{cs::kGroup, cs::kLineWeight,
                                        LineweightDisplay(props.LineWeightRaw()), false,
                                        PropertyKind::Enum});
            rows.push_back(PropertyItem{cs::kGroup, "透明度", "ByLayer", true,
                                        PropertyKind::Enum});
            rows.push_back(PropertyItem{cs::kGroup, "超链接", "", true,
                                        PropertyKind::Text});

            rows.push_back(PropertyItem{kMisc, "mleaderScale", number(m->ContextScale()),
                                        false, PropertyKind::Number});
            {

                PropertyItem style{kMisc, "mleaderStyleName", mleader_style_name, false,
                                   PropertyKind::Enum};
                style.choices = std::move(mleader_style_choices);
                rows.push_back(std::move(style));
            }

            rows.push_back(PropertyItem{kMisc, "mleaderAnnotative", yes_no(m->IsAnnotative()),
                                        false, PropertyKind::Bool});

            {
                PropertyItem type{kLead, "mleaderTypeBs",
                                  leader_type_label(m->TypeBS()), false,
                                  PropertyKind::Enum};
                type.choices = {{"0", "无"}, {"1", "直线"}, {"2", "折线"}, {"3", "样条"}};
                rows.push_back(std::move(type));
            }
            {

                PropertyItem color{kLead, "mleaderLineColor",
                                   color_text(m->TopLineColor()), false,
                                   PropertyKind::Enum};
                color.choices = mleader_color_choices;
                rows.push_back(std::move(color));
            }
            {

                PropertyItem line_type{kLead, "mleaderLineType", line_type_name, false,
                                       PropertyKind::Enum};
                line_type.choices = std::move(line_type_choices);
                rows.push_back(std::move(line_type));
            }
            {

                PropertyItem lw{kLead, "mleaderLineWeight",
                                lineweight_text(m->TopLineWeight()), false,
                                PropertyKind::Enum};
                lw.choices = {{"-2", "ByBlock"}, {"-1", "ByLayer"}, {"-3", "Default"}};
                rows.push_back(std::move(lw));
            }
            {

                PropertyItem arrow{kLead, "mleaderArrowType", arrow_name, false,
                                   PropertyKind::Enum};
                arrow.choices = std::move(arrow_choices);
                rows.push_back(std::move(arrow));
            }
            rows.push_back(PropertyItem{kLead, "mleaderArrowSize", number(m->CtxArrowSize()),
                                        false, PropertyKind::Number});
            rows.push_back(PropertyItem{kLead, "mleaderHasLanding",
                                        yes_no(m->HasLanding()), false,
                                        PropertyKind::Bool});
            rows.push_back(PropertyItem{kLead, "mleaderDoglegLength",
                                        number(m->DoglegLength()), false,
                                        PropertyKind::Number});
            rows.push_back(PropertyItem{kLead, "mleaderIsTextExtended",
                                        yes_no(m->IsTextExtended()), false,
                                        PropertyKind::Bool});

            rows.push_back(PropertyItem{kText, "mleaderContentText", m->ContentText(),
                                        false, PropertyKind::Text});
            {

                PropertyItem content_style{kText, "mleaderContentStyleName",
                                           content_style_name, false,
                                           PropertyKind::Enum};
                content_style.choices = std::move(content_style_choices);
                rows.push_back(std::move(content_style));
            }
            {

                PropertyItem align{kText, "mleaderAlign",
                                   align_label(m->MTextAlignment()), false,
                                   PropertyKind::Enum};
                align.choices = {{"1", "左"}, {"2", "中"}, {"3", "右"}};
                rows.push_back(std::move(align));
            }
            {

                PropertyItem direction{kText, "mleaderDirection",
                                       angle_label(m->TextAngleType()), false,
                                       PropertyKind::Enum};
                direction.choices = {
                    {"0", "水平"}, {"1", "随样式"}, {"2", "始终向右"}};
                rows.push_back(std::move(direction));
            }
            rows.push_back(PropertyItem{kText, "mleaderContentWidth",
                                        number(m->ContentWidth()), false,
                                        PropertyKind::Number});
            rows.push_back(PropertyItem{kText, "mleaderTextHeight",
                                        number(m->MTextHeight()), false,
                                        PropertyKind::Number});
            {
                PropertyItem rot{kText, "mleaderContentRotation",
                                 number(m->ContentRotation()), false,
                                 PropertyKind::Number};
                rot.degrees = true;
                rows.push_back(std::move(rot));
            }
            rows.push_back(PropertyItem{kText, "mleaderMTextLineSpacingFactor",
                                        number(m->MTextLineSpacingFactor()), false,
                                        PropertyKind::Number});
            const double line_spacing =
                m->MTextHeight() * (5.0 / 3.0) * m->MTextLineSpacingFactor();
            rows.push_back(PropertyItem{kText, "mleaderLineSpacing", fixed4(line_spacing),
                                        true, PropertyKind::Number});
            {
                PropertyItem ls{kText, "mleaderMTextLineSpacingStyle",
                                spacing_style_label(m->MTextLineSpacingStyle()), false,
                                PropertyKind::Enum};
                ls.choices = {{"1", "至少"}, {"2", "固定"}};
                rows.push_back(std::move(ls));
            }
            rows.push_back(PropertyItem{kText, "mleaderIsBgFill",
                                        yes_no(m->MTextIsBgFill()), false,
                                        PropertyKind::Bool});
            {

                PropertyItem attachment{kText, "mleaderStyleAttachment",
                                        connection_type_label(m->StyleAttachment()), false,
                                        PropertyKind::Enum};
                attachment.choices = {{"0", "水平"}, {"1", "垂直"}};
                rows.push_back(std::move(attachment));
            }
            {

                std::vector<PropertyItem::Choice> attach_choices;
                attach_choices.reserve(9);
                for (int i = 0; i <= 8; ++i)
                    attach_choices.push_back(PropertyItem::Choice{
                        std::to_string(i), attach_label(i)});
                PropertyItem attach_top{kText, "mleaderAttachTop",
                                        attach_label(m->TextLeft()), false,
                                        PropertyKind::Enum};
                attach_top.choices = attach_choices;
                rows.push_back(std::move(attach_top));
                PropertyItem attach_bottom{kText, "mleaderAttachBottom",
                                           attach_label(m->TextRight()), false,
                                           PropertyKind::Enum};
                attach_bottom.choices = std::move(attach_choices);
                rows.push_back(std::move(attach_bottom));
            }
            rows.push_back(PropertyItem{kText, "mleaderLandingGap",
                                        number(m->LandingGap()), false,
                                        PropertyKind::Number});

            rows.push_back(PropertyItem{kText, "mleaderHasTextFrame",
                                        yes_no(m->HasTextFrame()), false,
                                        PropertyKind::Bool});
            return rows;
        }
    }

    for (const auto& row : entity->CustomProperties()) {
        PropertyKind kind = PropertyKind::Text;
        switch (row.kind) {
            case dwg::core::edit::PropertyValueKind::kText: kind = PropertyKind::Text; break;
            case dwg::core::edit::PropertyValueKind::kNumber: kind = PropertyKind::Number; break;
            case dwg::core::edit::PropertyValueKind::kBool: kind = PropertyKind::Bool; break;
            case dwg::core::edit::PropertyValueKind::kEnum: kind = PropertyKind::Enum; break;
        }
        PropertyItem item{row.group, row.name, row.value, row.read_only, kind};

        item.degrees = row.degrees;

        for (const auto& c : row.choices)
            item.choices.push_back(PropertyItem::Choice{c.value, c.label});
        rows.push_back(std::move(item));
    }
    return rows;
}

std::vector<GripPoint> Editor::Grips(std::uint64_t handle) const {
    std::vector<GripPoint> out;
    const auto* entity = impl_->db.impl_->document.FindEntity(handle);
    if (!entity) return out;
    for (const auto& g : entity->Grips())
        out.push_back(GripPoint{static_cast<int>(g.index), ToPoint(g.position), g.role});
    return out;
}

EditOutcome Editor::MoveGrip(std::uint64_t handle, int grip_index, Point to) {
    const auto status = impl_->session.Apply(
        handle, EditCommand::MoveGrip(static_cast<std::uint32_t>(grip_index), ToVec3(to)));
    if (status.ok) impl_->InvalidateSnapshot();
    return EditOutcome{status.ok, status.reason};
}

EditOutcome Editor::Translate(std::uint64_t handle, double dx, double dy, double dz) {
    const auto status =
        impl_->session.Apply(handle, EditCommand::Translate(Vec3{dx, dy, dz}));
    if (status.ok) impl_->InvalidateSnapshot();
    return EditOutcome{status.ok, status.reason};
}

EditOutcome Editor::TranslateGroup(const std::vector<std::uint64_t>& handles, double dx,
                                   double dy, double dz) {

    const auto status =
        impl_->session.ApplyToGroup(handles, EditCommand::Translate(Vec3{dx, dy, dz}));
    if (status.ok) impl_->InvalidateSnapshot();
    return EditOutcome{status.ok, status.reason};
}

Transform2d Transform2d::Rotation(double radians, double cx, double cy) {

    const double cs = std::cos(radians);
    const double sn = std::sin(radians);
    Transform2d rot;
    rot.a = cs; rot.b = sn; rot.c = -sn; rot.d = cs;
    rot.tx = cx - (cs * cx - sn * cy);
    rot.ty = cy - (sn * cx + cs * cy);
    return rot;
}

Transform2d Transform2d::Scale(double k, double cx, double cy) {
    Transform2d s;
    s.a = k; s.d = k;
    s.tx = cx - k * cx;
    s.ty = cy - k * cy;
    return s;
}

Transform2d Transform2d::Translation(double dx, double dy) {
    Transform2d t;
    t.tx = dx;
    t.ty = dy;
    return t;
}

Transform2d Transform2d::Compose(const Transform2d& inner) const noexcept {
    Transform2d r;
    r.a = a * inner.a + c * inner.b;
    r.b = b * inner.a + d * inner.b;
    r.c = a * inner.c + c * inner.d;
    r.d = b * inner.c + d * inner.d;
    r.tx = a * inner.tx + c * inner.ty + tx;
    r.ty = b * inner.tx + d * inner.ty + ty;
    return r;
}

static dwg::core::Matrix2d ToCoreMatrix(const Transform2d& m) {
    return dwg::core::Matrix2d(m.a, m.b, m.c, m.d, m.tx, m.ty);
}

EditOutcome Editor::Transform(std::uint64_t handle, const Transform2d& m) {
    const auto status = impl_->session.Apply(handle, EditCommand::Transform(ToCoreMatrix(m)));
    if (status.ok) impl_->InvalidateSnapshot();
    return EditOutcome{status.ok, status.reason};
}

EditOutcome Editor::TransformGroup(const std::vector<std::uint64_t>& handles,
                                   const Transform2d& m) {
    const auto status =
        impl_->session.ApplyToGroup(handles, EditCommand::Transform(ToCoreMatrix(m)));
    if (status.ok) impl_->InvalidateSnapshot();
    return EditOutcome{status.ok, status.reason};
}

namespace {

[[nodiscard]] std::string ValidateMLeaderHandleScalar(const std::string& key, double value,
                                                       const dwg::core::Document& doc) {
    if (key != "mleaderLineType" && key != "mleaderContentStyleName" &&
        key != "mleaderStyleName" && key != "mleaderArrowType")
        return {};
    if (!std::isfinite(value) || value < 0.0 || value > 9007199254740992.0 ||
        std::trunc(value) != value) {
        if (key == "mleaderLineType") return "引线线型句柄必须是非负整数";
        if (key == "mleaderContentStyleName") return "文字样式句柄必须是非负整数";
        if (key == "mleaderStyleName") return "多重引线样式句柄必须是非负整数";
        return "箭头类型句柄必须是非负整数";
    }
    const auto handle = static_cast<std::uint64_t>(value);
    if (handle == 0) return {};
    const auto idx = BuildSymbolNameIndex(doc);
    if (key == "mleaderLineType") {
        if (idx.ltype_names.find(handle) == idx.ltype_names.end())
            return "本图没有该线型句柄（句柄不存在或名未解出）";
    } else if (key == "mleaderContentStyleName") {
        if (idx.style_names.find(handle) == idx.style_names.end())
            return "本图没有该文字样式句柄（句柄不存在或名未解出）";
    } else if (key == "mleaderStyleName") {
        if (idx.mleader_style_names.find(handle) == idx.mleader_style_names.end())
            return "本图没有该多重引线样式句柄（句柄不存在或名未解出）";
    } else {
        const auto it = idx.block_names.find(handle);
        if (it == idx.block_names.end() || !IsArrowheadBlockName(it->second))
            return "本图没有该箭头块句柄（须为标准箭头块）";
    }
    return {};
}
}

EditOutcome Editor::SetScalar(std::uint64_t handle, const std::string& key, double value) {

    if (const auto reason = ValidateMLeaderHandleScalar(key, value, impl_->db.impl_->document);
        !reason.empty())
        return EditOutcome{false, reason};

    if (key.size() == 8 && key.compare(0, 7, "vertex.") == 0) {
        const char axis = key[7];
        if ((axis == 'x' || axis == 'y' || axis == 'z') &&
            dynamic_cast<const dwg::core::Polyline3d*>(
                impl_->db.impl_->document.FindEntity(handle)) != nullptr) {
            for (const auto& e : impl_->db.impl_->document.Entities()) {
                if (!e) continue;
                const auto* v = dynamic_cast<const dwg::core::Vertex3d*>(e.get());
                if (v == nullptr || v->OwnerHandle() != handle) continue;
                const auto status = impl_->session.Apply(
                    v->HandleId(), EditCommand::SetScalar(std::string(1, axis), value),
                    "三维多段线顶点");
                if (status.ok) impl_->InvalidateSnapshot();
                return EditOutcome{status.ok, status.reason};
            }
            return EditOutcome{false, "三维多段线没有顶点帧"};
        }
    }
    const auto status = impl_->session.Apply(handle, EditCommand::SetScalar(key, value));
    if (status.ok) impl_->InvalidateSnapshot();
    return EditOutcome{status.ok, status.reason};
}

EditOutcome Editor::SetText(std::uint64_t handle, const std::string& key,
                            const std::string& value) {
    const auto status = impl_->session.Apply(handle, EditCommand::SetText(key, value));
    if (status.ok) impl_->InvalidateSnapshot();
    return EditOutcome{status.ok, status.reason};
}

EditOutcome Editor::SetLwPolylineVertices(std::uint64_t handle,
                                          const std::vector<std::array<double, 2>>& pts,
                                          const std::vector<double>& bulges) {
    return SetLwPolylineVertices(handle, pts, bulges, {}, {});
}

EditOutcome Editor::SetLwPolylineVertices(std::uint64_t handle,
                                          const std::vector<std::array<double, 2>>& pts,
                                          const std::vector<double>& bulges,
                                          const std::vector<double>& start_widths,
                                          const std::vector<double>& end_widths) {

    if (pts.size() < 2) return EditOutcome{false, "LWPOLYLINE 顶点不足两枚"};
    if (!bulges.empty() && bulges.size() != pts.size())
        return EditOutcome{false, "凸度列与顶点列不等长"};
    const bool has_start_widths = !start_widths.empty();
    const bool has_end_widths = !end_widths.empty();
    if (has_start_widths != has_end_widths)
        return EditOutcome{false, "逐顶点起/终宽列须同时给出"};
    if (has_start_widths && (start_widths.size() != pts.size() ||
                             end_widths.size() != pts.size()))
        return EditOutcome{false, "逐顶点宽列与顶点列不等长"};
    std::vector<Vec2> vertices;
    vertices.reserve(pts.size());
    for (const auto& p : pts) {
        if (!std::isfinite(p[0]) || !std::isfinite(p[1]))
            return EditOutcome{false, "LWPOLYLINE 顶点非有限"};
        vertices.push_back(Vec2{p[0], p[1]});
    }
    for (const double b : bulges) {
        if (!std::isfinite(b)) return EditOutcome{false, "LWPOLYLINE 凸度非有限"};
    }
    for (const double w : start_widths) {
        if (!std::isfinite(w)) return EditOutcome{false, "LWPOLYLINE 起点宽非有限"};
    }
    for (const double w : end_widths) {
        if (!std::isfinite(w)) return EditOutcome{false, "LWPOLYLINE 端点宽非有限"};
    }
    const auto status = impl_->session.Apply(
        handle,
        EditCommand::SetPolyline(std::move(vertices), bulges, start_widths, end_widths),
        "多段线整列编辑");
    if (status.ok) impl_->InvalidateSnapshot();
    return EditOutcome{status.ok, status.reason};
}

EditOutcome Editor::SetColorIndex(std::uint64_t handle, int aci) {
    const auto status = impl_->session.Apply(
        handle, EditCommand::SetColorIndex(static_cast<std::uint16_t>(aci)));
    if (status.ok) impl_->InvalidateSnapshot();
    return EditOutcome{status.ok, status.reason};
}

EditOutcome Editor::SetLayer(std::uint64_t handle, std::uint64_t layer_handle) {

    if (layer_handle == 0) return EditOutcome{false, "图层句柄为 0"};
    const auto idx = BuildSymbolNameIndex(impl_->db.impl_->document);
    if (idx.layer_names.find(layer_handle) == idx.layer_names.end())
        return EditOutcome{false, "本图没有该图层句柄（句柄不存在或名未解出）"};
    const auto status = impl_->session.Apply(handle, EditCommand::SetLayer(layer_handle));
    if (status.ok) impl_->InvalidateSnapshot();
    return EditOutcome{status.ok, status.reason};
}

EditOutcome Editor::SetLinetype(std::uint64_t handle, std::uint64_t ltype_handle) {
    if (ltype_handle != 0) {
        const auto idx = BuildSymbolNameIndex(impl_->db.impl_->document);
        if (idx.ltype_names.find(ltype_handle) == idx.ltype_names.end())
            return EditOutcome{false, "本图没有该线型句柄（句柄不存在或名未解出）"};
    }
    const auto status = impl_->session.Apply(handle, EditCommand::SetLinetype(ltype_handle));
    if (status.ok) impl_->InvalidateSnapshot();
    return EditOutcome{status.ok, status.reason};
}

EditOutcome Editor::SetLinetypeSlot(std::uint64_t handle, LinetypeSlot slot) {

    if (slot == LinetypeSlot::Explicit)
        return EditOutcome{false,
                           "显式线型档必须给句柄（用 SetLinetype），"
                           "SetLinetypeSlot 只收 ByLayer/ByBlock/Continuous"};
    const auto status = impl_->session.Apply(
        handle, EditCommand::SetLinetypeSlot(
                    static_cast<dwg::core::edit::LinetypeSlot>(slot)));
    if (status.ok) impl_->InvalidateSnapshot();
    return EditOutcome{status.ok, status.reason};
}

EditOutcome Editor::SetLineWeight(std::uint64_t handle, int raw_code) {
    const auto status = impl_->session.Apply(handle, EditCommand::SetLineWeight(raw_code));
    if (status.ok) impl_->InvalidateSnapshot();
    return EditOutcome{status.ok, status.reason};
}

EditOutcome Editor::SetInvisible(std::uint64_t handle, bool invisible) {
    const auto status = impl_->session.Apply(handle, EditCommand::SetInvisible(invisible));
    if (status.ok) impl_->InvalidateSnapshot();
    return EditOutcome{status.ok, status.reason};
}

std::string Editor::LayerName(std::uint64_t layer_handle) const {
    if (layer_handle == 0) return {};
    const auto idx = BuildSymbolNameIndex(impl_->db.impl_->document);
    const auto it = idx.layer_names.find(layer_handle);
    return it != idx.layer_names.end() ? it->second : std::string();
}

std::string Editor::LinetypeName(std::uint64_t ltype_handle) const {
    if (ltype_handle == 0) return {};
    const auto idx = BuildSymbolNameIndex(impl_->db.impl_->document);
    const auto it = idx.ltype_names.find(ltype_handle);
    return it != idx.ltype_names.end() ? it->second : std::string();
}

std::uint64_t Editor::FindLinetype(const std::string& name) const {
    if (name.empty()) return 0;
    const auto idx = BuildSymbolNameIndex(impl_->db.impl_->document);
    const auto it = idx.ltype_by_name.find(name);
    return it != idx.ltype_by_name.end() ? it->second : 0;
}

std::uint64_t Editor::FindLayer(const std::string& name) const {
    if (name.empty()) return 0;
    const auto idx = BuildSymbolNameIndex(impl_->db.impl_->document);
    const auto it = idx.layer_by_name.find(name);
    return it != idx.layer_by_name.end() ? it->second : 0;
}

std::vector<std::string> Editor::LayerNames() const {
    const auto idx = BuildSymbolNameIndex(impl_->db.impl_->document);
    std::vector<std::string> names;
    names.reserve(idx.layer_names.size());
    for (const auto& [handle, name] : idx.layer_names) names.push_back(name);
    std::sort(names.begin(), names.end());
    return names;
}

std::vector<std::string> Editor::LinetypeNames() const {
    const auto idx = BuildSymbolNameIndex(impl_->db.impl_->document);
    std::vector<std::string> names;
    names.reserve(idx.ltype_names.size());
    for (const auto& [handle, name] : idx.ltype_names) names.push_back(name);
    std::sort(names.begin(), names.end());
    return names;
}

EditOutcome Editor::SetColorIndexGroup(const std::vector<std::uint64_t>& handles, int aci) {
    const auto status = impl_->session.ApplyToGroup(
        handles, EditCommand::SetColorIndex(static_cast<std::uint16_t>(aci)), "统一颜色");
    if (status.ok) impl_->InvalidateSnapshot();
    return EditOutcome{status.ok, status.reason};
}

EditOutcome Editor::SetLineWeightGroup(const std::vector<std::uint64_t>& handles,
                                       int raw_code) {
    const auto status =
        impl_->session.ApplyToGroup(handles, EditCommand::SetLineWeight(raw_code), "统一线宽");
    if (status.ok) impl_->InvalidateSnapshot();
    return EditOutcome{status.ok, status.reason};
}

EditOutcome Editor::SetInvisibleGroup(const std::vector<std::uint64_t>& handles,
                                      bool invisible) {
    const auto status =
        impl_->session.ApplyToGroup(handles, EditCommand::SetInvisible(invisible), "统一可见性");
    if (status.ok) impl_->InvalidateSnapshot();
    return EditOutcome{status.ok, status.reason};
}

EditOutcome Editor::SetLinetypeScaleGroup(const std::vector<std::uint64_t>& handles,
                                          double scale) {
    if (!(scale > 0.0)) return EditOutcome{false, "线型比例必须为正"};
    const auto status = impl_->session.ApplyToGroup(
        handles, EditCommand::SetScalar("linetypeScale", scale), "统一线型比例");
    if (status.ok) impl_->InvalidateSnapshot();
    return EditOutcome{status.ok, status.reason};
}

EditOutcome Editor::SetScalarGroup(const std::vector<std::uint64_t>& handles,
                                   const std::string& key, double value) {

    if (const auto reason = ValidateMLeaderHandleScalar(key, value, impl_->db.impl_->document);
        !reason.empty())
        return EditOutcome{false, reason};
    const auto status = impl_->session.ApplyToGroup(handles, EditCommand::SetScalar(key, value),
                                                    "统一 " + key);
    if (status.ok) impl_->InvalidateSnapshot();
    return EditOutcome{status.ok, status.reason};
}

EditOutcome Editor::SetTextGroup(const std::vector<std::uint64_t>& handles,
                                 const std::string& key, const std::string& value) {
    const auto status = impl_->session.ApplyToGroup(handles, EditCommand::SetText(key, value),
                                                    "统一 " + key);
    if (status.ok) impl_->InvalidateSnapshot();
    return EditOutcome{status.ok, status.reason};
}

EditOutcome Editor::SetLayerGroup(const std::vector<std::uint64_t>& handles,
                                  std::uint64_t layer_handle) {
    if (layer_handle == 0) return EditOutcome{false, "图层句柄为 0"};
    const auto idx = BuildSymbolNameIndex(impl_->db.impl_->document);
    if (idx.layer_names.find(layer_handle) == idx.layer_names.end())
        return EditOutcome{false, "本图没有该图层句柄（句柄不存在或名未解出）"};
    const auto status =
        impl_->session.ApplyToGroup(handles, EditCommand::SetLayer(layer_handle), "统一图层");
    if (status.ok) impl_->InvalidateSnapshot();
    return EditOutcome{status.ok, status.reason};
}

EditOutcome Editor::SetLinetypeGroup(const std::vector<std::uint64_t>& handles,
                                     std::uint64_t ltype_handle) {
    if (ltype_handle != 0) {
        const auto idx = BuildSymbolNameIndex(impl_->db.impl_->document);
        if (idx.ltype_names.find(ltype_handle) == idx.ltype_names.end())
            return EditOutcome{false, "本图没有该线型句柄（句柄不存在或名未解出）"};
    }
    const auto status =
        impl_->session.ApplyToGroup(handles, EditCommand::SetLinetype(ltype_handle), "统一线型");
    if (status.ok) impl_->InvalidateSnapshot();
    return EditOutcome{status.ok, status.reason};
}

EditOutcome Editor::SetLinetypeSlotGroup(const std::vector<std::uint64_t>& handles,
                                         LinetypeSlot slot) {
    if (slot == LinetypeSlot::Explicit)
        return EditOutcome{false,
                           "显式线型档必须给句柄（用 SetLinetypeGroup），"
                           "SetLinetypeSlotGroup 只收 ByLayer/ByBlock/Continuous"};
    const auto status = impl_->session.ApplyToGroup(
        handles, EditCommand::SetLinetypeSlot(
                     static_cast<dwg::core::edit::LinetypeSlot>(slot)),
        "统一线型档");
    if (status.ok) impl_->InvalidateSnapshot();
    return EditOutcome{status.ok, status.reason};
}

std::vector<std::string> Editor::CreatableTypes() const {
    std::vector<std::string> names;
    for (const auto& d : dwg::core::objects::EntityFactory::Instance().Registered())
        names.emplace_back(d.display_name);
    return names;
}

std::uint64_t Editor::Create(const std::string& type_name,
                             std::uint64_t layer_handle) {
    if (!NewEntityLayerValid(*this, layer_handle)) return 0;
    auto& factory = dwg::core::objects::EntityFactory::Instance();
    for (const auto& d : factory.Registered()) {
        if (d.display_name != type_name) continue;
        auto entity = factory.Create(d.type, 0);
        if (!entity) return 0;

        if (layer_handle != 0) entity->SetLayerHandle(layer_handle);
        const auto handle = impl_->session.Add(std::move(entity), "新建 " + type_name);
        if (handle != 0) impl_->InvalidateSnapshot();
        return handle;
    }
    return 0;
}

std::uint64_t Editor::CreateInsert(const std::string& block_name, double x, double y,
                                   double scale, double rotation_deg,
                                   std::uint64_t layer_handle) {

    if (block_name.empty() || block_name.front() == '*') return 0;
    if (!(scale > 0.0)) return 0;
    if (!NewEntityLayerValid(*this, layer_handle)) return 0;

    std::uint64_t block_handle = 0;
    for (const auto& header : impl_->db.BlockHeaders()) {
        if (header.name == block_name) {
            block_handle = header.handle;
            break;
        }
    }
    if (block_handle == 0) return 0;

    auto& factory = dwg::core::objects::EntityFactory::Instance();
    auto entity = factory.Create(dwg::core::EntityType::kInsert, 0);
    if (!entity) return 0;
    auto* insert = dynamic_cast<dwg::core::Insert*>(entity.get());
    if (!insert) return 0;
    insert->SetPosition(Vec3{x, y, 0.0});
    insert->SetScale(scale, scale, scale);
    constexpr double kDegToRad = 0.017453292519943295;
    insert->SetRotation(rotation_deg * kDegToRad);
    insert->SetBlockHandle(block_handle);
    if (layer_handle != 0) insert->SetLayerHandle(layer_handle);
    const auto handle = impl_->session.Add(std::move(entity), "新建 Insert");
    if (handle != 0) impl_->InvalidateSnapshot();
    return handle;
}

std::uint64_t Editor::CreateDimension(const std::string& dim_kind,
                                      const std::vector<std::array<double, 2>>& pts,
                                      double text_x, double text_y, double measurement,
                                      std::uint64_t layer_handle) {
    if (!NewEntityLayerValid(*this, layer_handle)) return 0;

    dwg::core::DimSubtype subtype = dwg::core::DimSubtype::kLinear;
    if (dim_kind == "linear") {
        subtype = dwg::core::DimSubtype::kLinear;
    } else if (dim_kind == "aligned") {
        subtype = dwg::core::DimSubtype::kAligned;
    } else if (dim_kind == "angular") {
        subtype = dwg::core::DimSubtype::kAng3pt;
    } else if (dim_kind == "radius") {
        subtype = dwg::core::DimSubtype::kRadius;
    } else if (dim_kind == "diameter") {
        subtype = dwg::core::DimSubtype::kDiameter;
    } else {
        return 0;
    }

    auto& factory = dwg::core::objects::EntityFactory::Instance();
    auto entity = factory.Create(dwg::core::EntityType::kDimension, 0);
    if (!entity) return 0;
    auto* dim = dynamic_cast<dwg::core::DimensionBase*>(entity.get());
    if (!dim) return 0;
    dim->SetSubtype(subtype);
    for (const auto& pt : pts) dim->AddPoint(Vec3{pt[0], pt[1], 0.0});

    if (subtype == dwg::core::DimSubtype::kLinear && pts.size() >= 2) {
        if (auto* lin = dynamic_cast<dwg::core::DimensionLinear*>(dim)) {
            const double dx = std::fabs(pts[1][0] - pts[0][0]);
            const double dy = std::fabs(pts[1][1] - pts[0][1]);
            const bool vertical = dx <= 1e-9 * (dy > 1.0 ? dy : 1.0) && dy > 1e-9;
            lin->SetDimRotation(vertical ? 1.5707963267948966 : 0.0);
        }
    }
    dim->SetTextMid(dwg::core::Vec2{text_x, text_y});
    dim->SetMeasurement(measurement);
    if (layer_handle != 0) dim->SetLayerHandle(layer_handle);
    const auto handle = impl_->session.Add(std::move(entity), "新建 Dimension");
    if (handle != 0) impl_->InvalidateSnapshot();
    return handle;
}

std::uint64_t Editor::CreateLwPolyline(const std::vector<std::array<double, 2>>& pts,
                                       bool closed, std::uint64_t layer_handle) {
    return CreateLwPolylineEx(pts, {}, {}, {}, closed, 0.0, layer_handle);
}

std::uint64_t Editor::CreateLwPolylineEx(const std::vector<std::array<double, 2>>& pts,
                                         const std::vector<double>& bulges,
                                         const std::vector<double>& start_widths,
                                         const std::vector<double>& end_widths,
                                         bool closed, double constant_width,
                                         std::uint64_t layer_handle) {

    if (pts.size() < 2) return 0;
    if (!NewEntityLayerValid(*this, layer_handle)) return 0;
    for (const auto& p : pts) {
        if (!std::isfinite(p[0]) || !std::isfinite(p[1])) return 0;
    }

    if (!bulges.empty() && bulges.size() != pts.size()) return 0;
    if (start_widths.size() != end_widths.size()) return 0;
    if (!start_widths.empty() && start_widths.size() != pts.size()) return 0;
    if (!std::isfinite(constant_width) || constant_width < 0.0) return 0;
    for (const double b : bulges) {
        if (!std::isfinite(b)) return 0;
    }
    for (const double w : start_widths) {
        if (!std::isfinite(w) || w < 0.0) return 0;
    }
    for (const double w : end_widths) {
        if (!std::isfinite(w) || w < 0.0) return 0;
    }

    auto& factory = dwg::core::objects::EntityFactory::Instance();
    auto entity = factory.Create(dwg::core::EntityType::kLwPolyline, 0);
    if (!entity) return 0;
    auto* poly = dynamic_cast<dwg::core::LwPolyline*>(entity.get());
    if (!poly) return 0;
    std::vector<Vec2> vertices;
    vertices.reserve(pts.size());
    for (const auto& p : pts) vertices.push_back(Vec2{p[0], p[1]});
    poly->SetPoints(std::move(vertices));
    if (!bulges.empty()) poly->SetBulges(bulges);
    if (!start_widths.empty()) {
        poly->SetVertexStartWidths(start_widths);
        poly->SetVertexEndWidths(end_widths);
    }
    poly->SetConstantWidth(constant_width);
    poly->SetClosed(closed);
    if (layer_handle != 0) poly->SetLayerHandle(layer_handle);
    const auto handle = impl_->session.Add(std::move(entity), "新建 LwPolyline");
    if (handle != 0) impl_->InvalidateSnapshot();
    return handle;
}

std::uint64_t Editor::CreateEllipse(double cx, double cy, double major_x, double major_y,
                                    double axis_ratio, std::uint64_t layer_handle) {

    if (!std::isfinite(cx) || !std::isfinite(cy)) return 0;
    if (!NewEntityLayerValid(*this, layer_handle)) return 0;
    if (!std::isfinite(major_x) || !std::isfinite(major_y)) return 0;
    if (major_x == 0.0 && major_y == 0.0) return 0;
    if (!(axis_ratio > 0.0) || !std::isfinite(axis_ratio)) return 0;

    auto& factory = dwg::core::objects::EntityFactory::Instance();
    auto entity = factory.Create(dwg::core::EntityType::kEllipse, 0);
    if (!entity) return 0;
    auto* ellipse = dynamic_cast<dwg::core::Ellipse*>(entity.get());
    if (!ellipse) return 0;
    constexpr double kTwoPi = 6.283185307179586476925286766559;
    ellipse->SetCenter(Vec2{cx, cy});
    ellipse->SetElevation(0.0);
    ellipse->SetMajorAxis(Vec3{major_x, major_y, 0.0});
    ellipse->SetAxisRatio(axis_ratio);
    ellipse->SetStartAngle(0.0);
    ellipse->SetEndAngle(kTwoPi);
    ellipse->SetExtrusion(Vec3{0.0, 0.0, 1.0});
    if (layer_handle != 0) ellipse->SetLayerHandle(layer_handle);
    const auto handle = impl_->session.Add(std::move(entity), "新建 Ellipse");
    if (handle != 0) impl_->InvalidateSnapshot();
    return handle;
}

std::uint64_t Editor::CreateAttrib(const BlockAttribItem& spec, std::uint64_t owner) {

    if (spec.tag.empty()) return 0;
    if (!std::isfinite(spec.x) || !std::isfinite(spec.y)) return 0;
    if (!(spec.height > 0.0) || !std::isfinite(spec.height)) return 0;
    if (!std::isfinite(spec.rotation)) return 0;
    if (!(spec.width_factor > 0.0) || !std::isfinite(spec.width_factor)) return 0;
    if (!std::isfinite(spec.align_x) || !std::isfinite(spec.align_y)) return 0;

    auto& factory = dwg::core::objects::EntityFactory::Instance();
    auto entity = factory.Create(dwg::core::EntityType::kAttrib, 0);
    if (!entity) return 0;
    auto* attrib = dynamic_cast<dwg::core::Attrib*>(entity.get());
    if (!attrib) return 0;
    attrib->SetTag(spec.tag);
    attrib->SetValue(spec.value);
    attrib->SetInsertion(Vec2{spec.x, spec.y});
    attrib->SetHeight(spec.height);
    attrib->SetRotation(spec.rotation);
    attrib->SetWidthFactor(spec.width_factor);
    attrib->SetHorizMode(spec.halign);
    attrib->SetVertMode(spec.valign);
    if (spec.halign != 0 || spec.valign != 0)
        attrib->SetAlignmentPoint(Vec2{spec.align_x, spec.align_y});
    attrib->SetFlags(spec.flags);
    attrib->SetLockPosition(spec.lock_position);
    attrib->SetOwnerHandle(owner);
    const auto handle = impl_->session.Add(std::move(entity), "新建 Attrib");
    if (handle != 0) impl_->InvalidateSnapshot();
    return handle;
}

bool Editor::Remove(std::uint64_t handle) {
    std::string description;
    if (const auto* entity = impl_->db.impl_->document.FindEntity(handle))
        description = std::string("删除 ") + std::string(entity->TypeName());
    if (!impl_->session.Remove(handle, std::move(description))) return false;
    impl_->InvalidateSnapshot();
    return true;
}

bool Editor::Undo() {
    if (!impl_->session.Undo()) return false;
    impl_->InvalidateSnapshot();
    return true;
}

bool Editor::Redo() {
    if (!impl_->session.Redo()) return false;
    impl_->InvalidateSnapshot();
    return true;
}

bool Editor::CanUndo() const { return impl_->session.CanUndo(); }
bool Editor::CanRedo() const { return impl_->session.CanRedo(); }
int Editor::UndoDepth() const {
    const auto n = impl_->session.Records().size();
    return n > 2147483647u ? 2147483647 : static_cast<int>(n);
}

std::vector<HistoryItem> Editor::History() const {
    std::vector<HistoryItem> items;
    for (const auto& rec : impl_->session.Records()) {
        HistoryItem item;
        item.kind = KindName(rec.kind);
        item.handle = rec.handle;
        item.type = std::string(dwg::core::EntityTypeName(rec.type));
        item.description = rec.description;
        item.members = rec.members.empty() ? 1 : rec.members.size();
        items.push_back(std::move(item));
    }
    return items;
}

int AciNearestFromRgb(const int r, const int g, const int b) {
    return dwg::core::aci_palette::FromRgb(r, g, b);
}

}
