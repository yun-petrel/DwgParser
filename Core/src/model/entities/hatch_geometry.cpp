#include "dwg/core/model/entities/hatch_geometry.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace dwg::core {
namespace {

constexpr int kMaxRings = 256;
constexpr int kMaxRingPoints = 8000;
constexpr int kMaxLines = 4000;
constexpr int kMaxSegments = 50000;
constexpr double kEps = 1e-9;

[[nodiscard]] bool Fin(double v) { return std::isfinite(v); }

[[nodiscard]] Vec2 Add(Vec2 a, Vec2 b) { return Vec2{a.x + b.x, a.y + b.y}; }
[[nodiscard]] Vec2 Sub(Vec2 a, Vec2 b) { return Vec2{a.x - b.x, a.y - b.y}; }
[[nodiscard]] Vec2 Mul(Vec2 v, double k) { return Vec2{v.x * k, v.y * k}; }
[[nodiscard]] double Cross(Vec2 a, Vec2 b) { return a.x * b.y - a.y * b.x; }
[[nodiscard]] double Dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }
[[nodiscard]] Vec2 Rot(Vec2 v, double cos_v, double sin_v) {
    return Vec2{v.x * cos_v - v.y * sin_v, v.x * sin_v + v.y * cos_v};
}

[[nodiscard]] int ArcSampleCount(double a1, double a2) {
    const double span = std::fabs(a2 - a1) / 0.2;
    auto n = static_cast<int>(span);
    if (n < 4) n = 4;
    if (n > 4096) n = 4096;
    return n;
}

void SampleArc(std::vector<Vec2>& pts, const Vec2& c, double r, double a1, double a2) {
    const int n = ArcSampleCount(a1, a2);
    for (int k = 0; k <= n; ++k) {
        const double a = a1 + (a2 - a1) * k / n;
        pts.push_back(Vec2{c.x + r * std::cos(a), c.y + r * std::sin(a)});
    }
}

void SampleEllipse(std::vector<Vec2>& pts, const HatchSegment& s) {
    const double theta = std::atan2(s.major_axis.y, s.major_axis.x);
    const double ma = std::sqrt(s.major_axis.x * s.major_axis.x +
                                s.major_axis.y * s.major_axis.y);
    const double mi = ma * s.ratio;
    const double cos_t = std::cos(theta), sin_t = std::sin(theta);
    const int n = ArcSampleCount(s.start_angle, s.end_angle);
    for (int k = 0; k <= n; ++k) {
        const double t = s.start_angle + (s.end_angle - s.start_angle) * k / n;
        const double ct = std::cos(t), st = std::sin(t);
        pts.push_back(Vec2{s.center.x + ma * ct * cos_t - mi * st * sin_t,
                           s.center.y + ma * ct * sin_t + mi * st * cos_t});
    }
}

void AddPolyline(std::vector<Vec2>& pts, const HatchSegment& s) {
    const auto& poly = s.polyline_points;
    if (poly.empty()) return;
    if (s.bulges.empty() || s.bulges.size() != poly.size()) {
        pts.insert(pts.end(), poly.begin(), poly.end());
        return;
    }
    const int lim = s.closed ? static_cast<int>(poly.size())
                             : static_cast<int>(poly.size()) - 1;
    for (int k = 0; k < lim; ++k) {
        const std::size_t k0 = static_cast<std::size_t>(k);
        const std::size_t k1 = (k0 + 1) % poly.size();
        SampleBulge(pts, poly[k0], poly[k1], s.bulges[k0]);
    }
    if (!s.closed) pts.push_back(poly.back());
}

[[nodiscard]] std::vector<Vec2> CloseRing(std::vector<Vec2> pts) {
    std::vector<Vec2> r;
    r.reserve(pts.size());
    for (const auto& p : pts) {
        if (!Fin(p.x) || !Fin(p.y)) continue;
        if (!r.empty() && std::fabs(r.back().x - p.x) < kEps && std::fabs(r.back().y - p.y) < kEps)
            continue;
        r.push_back(p);
    }
    if (r.size() > 1 && std::fabs(r.front().x - r.back().x) < kEps &&
        std::fabs(r.front().y - r.back().y) < kEps)
        r.pop_back();
    return r;
}

struct Rect {
    double min_x = 0;
    double min_y = 0;
    double max_x = 0;
    double max_y = 0;
};

[[nodiscard]] Rect BoundsOf(const std::vector<std::vector<Vec2>>& rings) {
    Rect bb{std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity(),
            -std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity()};
    for (const auto& ring : rings) {
        for (const auto& p : ring) {
            if (p.x < bb.min_x) bb.min_x = p.x;
            if (p.y < bb.min_y) bb.min_y = p.y;
            if (p.x > bb.max_x) bb.max_x = p.x;
            if (p.y > bb.max_y) bb.max_y = p.y;
        }
    }
    return bb;
}

[[nodiscard]] bool InRing(const std::vector<Vec2>& ring, Vec2 p) {
    bool inside = false;
    for (std::size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++) {
        const Vec2 a = ring[i];
        const Vec2 b = ring[j];
        if ((a.y > p.y) != (b.y > p.y) &&
            p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x)
            inside = !inside;
    }
    return inside;
}

[[nodiscard]] bool InsidePoint(const std::vector<std::vector<std::size_t>>& groups,
                               const std::vector<std::vector<Vec2>>& rings, Vec2 p) {
    for (const auto& group : groups) {
        int parity = 0;
        for (const std::size_t idx : group)
            if (InRing(rings[idx], p)) ++parity;
        if ((parity & 1) == 1) return true;
    }
    return false;
}

[[nodiscard]] double SignedArea(const std::vector<Vec2>& r) {
    double a = 0;
    for (std::size_t i = 0, j = r.size() - 1; i < r.size(); j = i++)
        a += (r[j].x + r[i].x) * (r[j].y - r[i].y);
    return a / 2;
}

[[nodiscard]] std::vector<std::size_t> OutermostIndices(
    const std::vector<std::vector<Vec2>>& rings) {
    std::vector<double> area(rings.size());
    for (std::size_t i = 0; i < rings.size(); ++i) area[i] = std::fabs(SignedArea(rings[i]));
    std::vector<std::size_t> keep;
    for (std::size_t i = 0; i < rings.size(); ++i) {
        bool nested = false;
        for (std::size_t j = 0; j < rings.size() && !nested; ++j)
            if (j != i && area[j] > area[i] && InRing(rings[j], rings[i].front())) nested = true;
        if (!nested) keep.push_back(i);
    }
    return keep;
}

void Dash(std::vector<std::pair<Vec2, Vec2>>& out, Vec2 origin, Vec2 dir, double s_from,
          double s_to, const std::vector<double>& dashes, double phase) {
    double cycle = 0;
    for (double d : dashes) cycle += std::fabs(d);
    if (dashes.empty() || !(cycle > kEps)) {
        out.emplace_back(Add(origin, Mul(dir, s_from)), Add(origin, Mul(dir, s_to)));
        return;
    }

    double pos = std::floor((s_from + phase) / cycle) * cycle - phase;
    std::size_t idx = 0;
    for (int guard = 0; pos < s_to && guard < 200000; ++guard, idx = (idx + 1) % dashes.size()) {
        const double raw = dashes[idx];
        const double len = std::fabs(raw);
        const double next = pos + len;
        if (raw > 0) {
            const double a = std::max(pos, s_from);
            const double b = std::min(next, s_to);
            if (b - a > kEps) out.emplace_back(Add(origin, Mul(dir, a)), Add(origin, Mul(dir, b)));
        }
        if (len <= kEps) continue;
        pos = next;
    }
}

[[nodiscard]] std::pair<double, double> SpanOnLine(const Rect& bb, Vec2 origin, Vec2 d) {
    const Vec2 corners[4] = {Vec2{bb.min_x, bb.min_y}, Vec2{bb.max_x, bb.min_y},
                             Vec2{bb.min_x, bb.max_y}, Vec2{bb.max_x, bb.max_y}};
    double lo = std::numeric_limits<double>::infinity();
    double hi = -std::numeric_limits<double>::infinity();
    for (const auto& c : corners) {
        const double s = Dot(Sub(c, origin), d);
        if (s < lo) lo = s;
        if (s > hi) hi = s;
    }
    return {lo - 1, hi + 1};
}

[[nodiscard]] double Nat(double qx, double qy, Vec2 b, Vec2 d, double denom) {
    return ((qx - b.x) * d.y - (qy - b.y) * d.x) / denom;
}

void EmitLine(std::vector<std::pair<Vec2, Vec2>>& segs,
              const std::vector<std::vector<std::size_t>>& groups,
              const std::vector<std::vector<Vec2>>& rings, const Rect& bb, Vec2 origin, Vec2 dir,
              double phase, const std::vector<double>& dashes) {
    const auto [s_lo, s_hi] = SpanOnLine(bb, origin, dir);
    std::vector<double> xs{s_lo, s_hi};
    for (const auto& ring : rings) {
        for (std::size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++) {
            const Vec2 e = Sub(ring[i], ring[j]);
            const double den = Cross(dir, e);
            if (std::fabs(den) < kEps) continue;
            const Vec2 w = Sub(ring[j], origin);
            const double t = Cross(w, dir) / den;
            if (t < 0 || t > 1) continue;
            const double s = Cross(w, e) / den;
            if (s > s_lo && s < s_hi) xs.push_back(s);
        }
    }
    std::sort(xs.begin(), xs.end());

    std::vector<std::pair<double, double>> spans;
    for (std::size_t i = 0; i + 1 < xs.size(); ++i) {
        const double a = xs[i], b = xs[i + 1];
        if (b - a <= kEps) continue;
        const double mid = (a + b) / 2;
        if (!InsidePoint(groups, rings, Add(origin, Mul(dir, mid)))) continue;
        if (!spans.empty() && spans.back().second >= a - kEps)
            spans.back().second = std::max(spans.back().second, b);
        else
            spans.emplace_back(a, b);
    }
    for (const auto& [a, b] : spans) Dash(segs, origin, dir, a, b, dashes, phase);
}

}

void SampleBulge(std::vector<Vec2>& pts, Vec2 p1, Vec2 p2, double bulge) {
    if (std::fabs(bulge) < kEps) {
        pts.push_back(p1);
        pts.push_back(p2);
        return;
    }
    const Vec2 chord_vec = Sub(p2, p1);
    const double chord = std::sqrt(Dot(chord_vec, chord_vec));
    const double theta = 4 * std::atan(bulge);
    const double half = std::fabs(theta) / 2;
    if (chord < kEps || std::fabs(std::sin(half)) < kEps) {
        pts.push_back(p1);
        pts.push_back(p2);
        return;
    }
    const double r = chord / (2 * std::sin(half));
    const Vec2 mid = Mul(Add(p1, p2), 0.5);
    const Vec2 dir = Mul(chord_vec, 1.0 / chord);
    const Vec2 normal{-dir.y, dir.x};
    const double offset = r * std::cos(half) * (bulge > 0 ? 1.0 : -1.0);
    const Vec2 center = Add(mid, Mul(normal, offset));
    const double a1 = std::atan2(p1.y - center.y, p1.x - center.x);
    constexpr double kDeg2 = 3.14159265358979323846 / 90.0;
    const int steps = std::max(8, static_cast<int>(std::fabs(theta) / kDeg2));
    for (int i = 0; i <= steps; ++i) {
        const double a = a1 + theta * i / steps;
        pts.push_back(Vec2{center.x + r * std::cos(a), center.y + r * std::sin(a)});
    }
}

std::vector<std::vector<Vec2>> HatchBoundaryRings(const Hatch& hatch) {
    std::vector<std::vector<Vec2>> rings;
    for (const auto& path : hatch.Paths()) {
        if (path.segments.empty()) continue;
        std::vector<Vec2> pts;
        bool bad = false;
        for (const auto& seg : path.segments) {
            if (seg.is_polyline) {
                AddPolyline(pts, seg);
            } else if (seg.curve_type == 1) {
                pts.push_back(seg.p1);
                pts.push_back(seg.p2);
            } else if (seg.curve_type == 2) {
                SampleArc(pts, seg.center, seg.radius, seg.start_angle, seg.end_angle);
            } else if (seg.curve_type == 3) {
                SampleEllipse(pts, seg);
            } else {
                bad = true;
            }
            if (static_cast<int>(pts.size()) > kMaxRingPoints) bad = true;
            if (bad) break;
        }
        if (bad) return {};
        auto ring = CloseRing(std::move(pts));
        if (ring.size() < 3) continue;
        rings.push_back(std::move(ring));
        if (static_cast<int>(rings.size()) > kMaxRings) return {};
    }
    return rings;
}

std::vector<std::vector<std::size_t>> HatchFillGroups(
    const std::vector<std::vector<Vec2>>& rings, std::int16_t style) {
    std::vector<std::vector<std::size_t>> groups;
    if (rings.empty()) return groups;
    if (style == 2) {
        groups.reserve(rings.size());
        for (std::size_t i = 0; i < rings.size(); ++i) groups.push_back({i});
        return groups;
    }
    std::vector<std::size_t> members;
    if (style == 1) {
        members = OutermostIndices(rings);
    } else {
        members.reserve(rings.size());
        for (std::size_t i = 0; i < rings.size(); ++i) members.push_back(i);
    }
    if (members.empty()) return groups;
    groups.push_back(std::move(members));
    return groups;
}

std::vector<std::pair<Vec2, Vec2>> HatchPatternSegments(const Hatch& hatch) {
    std::vector<std::pair<Vec2, Vec2>> segs;
    if (hatch.SolidFill() || hatch.PatternLines().empty()) return segs;
    const double ang = hatch.PatternAngle();
    const double scale = hatch.PatternScale() > 0.0 ? hatch.PatternScale() : 1.0;
    if (!Fin(ang) || !Fin(scale) || scale <= 0.0) return segs;
    const auto rings = HatchBoundaryRings(hatch);
    if (rings.empty()) return segs;
    const auto groups = HatchFillGroups(rings, hatch.Style());
    if (groups.empty()) return segs;

    const double cos_a = std::cos(ang), sin_a = std::sin(ang);
    const Rect bb = BoundsOf(rings);
    if (!Fin(bb.min_x) || !Fin(bb.min_y) || !Fin(bb.max_x) || !Fin(bb.max_y)) return segs;

    for (const auto& line : hatch.PatternLines()) {
        const double base_x = line.base_point.x, base_y = line.base_point.y;
        const double off_x = line.offset.x, off_y = line.offset.y;
        if (!Fin(line.angle) || !Fin(base_x) || !Fin(base_y) || !Fin(off_x) || !Fin(off_y))
            continue;
        const double phi = ang + line.angle;
        const Vec2 dir{std::cos(phi), std::sin(phi)};

        const Vec2 b = Rot(Vec2{base_x, base_y}, cos_a, sin_a);
        const Vec2 o = Rot(Vec2{off_x, off_y}, cos_a, sin_a);
        const double denom = Cross(o, dir);
        const double stagger = Dot(o, dir);

        if (std::fabs(denom) < kEps) {
            EmitLine(segs, groups, rings, bb, b, dir, 0.0, line.dashes);
            if (static_cast<int>(segs.size()) > kMaxSegments) return {};
            continue;
        }
        const double n00 = Nat(bb.min_x, bb.min_y, b, dir, denom);
        const double n10 = Nat(bb.max_x, bb.min_y, b, dir, denom);
        const double n01 = Nat(bb.min_x, bb.max_y, b, dir, denom);
        const double n11 = Nat(bb.max_x, bb.max_y, b, dir, denom);
        const double n0 = std::min(std::min(n00, n10), std::min(n01, n11));
        const double n1 = std::max(std::max(n00, n10), std::max(n01, n11));
        if (!(n1 >= n0) || !Fin(n0) || !Fin(n1) || n1 - n0 > kMaxLines) return {};
        const long long first = static_cast<long long>(std::ceil(n0));
        const long long last = static_cast<long long>(std::floor(n1));
        for (long long n = first; n <= last; ++n) {
            const double nd = static_cast<double>(n);
            EmitLine(segs, groups, rings, bb, Add(b, Mul(o, nd)), dir, nd * stagger,
                     line.dashes);
            if (static_cast<int>(segs.size()) > kMaxSegments) return {};
        }
    }
    return segs;
}

}
