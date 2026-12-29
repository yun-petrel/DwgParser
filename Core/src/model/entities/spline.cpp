#include "dwg/core/model/entities/spline.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

#include "dwg/core/objects/nurbs_sampler.hpp"

namespace dwg::core {

namespace {

Vec3 SplineDeBoor3(const std::vector<Vec3>& ctrl, const std::vector<double>& weights,
                   bool weighted, const std::vector<double>& knots, int degree, double t) {
    int k = degree;
    for (int i = degree; i < static_cast<int>(knots.size()) - degree - 1; ++i)
        if (t >= knots[i] && t < knots[i + 1]) {
            k = i;
            break;
        }
    if (t >= knots[knots.size() - degree - 1]) k = static_cast<int>(knots.size()) - degree - 2;

    const int p = degree;
    std::vector<double> dx(static_cast<std::size_t>(p) + 1);
    std::vector<double> dy(static_cast<std::size_t>(p) + 1);
    std::vector<double> dz(static_cast<std::size_t>(p) + 1);
    std::vector<double> dw(static_cast<std::size_t>(p) + 1);
    for (int j = 0; j <= p; ++j) {
        const int idx = k - p + j;
        const double w = weighted ? weights[static_cast<std::size_t>(idx)] : 1.0;
        dx[static_cast<std::size_t>(j)] = ctrl[static_cast<std::size_t>(idx)].x * w;
        dy[static_cast<std::size_t>(j)] = ctrl[static_cast<std::size_t>(idx)].y * w;
        dz[static_cast<std::size_t>(j)] = ctrl[static_cast<std::size_t>(idx)].z * w;
        dw[static_cast<std::size_t>(j)] = w;
    }
    for (int r = 1; r <= p; ++r)
        for (int j = p; j >= r; --j) {
            const int i = k - p + j;
            const double denom = knots[static_cast<std::size_t>(i + p - r + 1)] -
                                 knots[static_cast<std::size_t>(i)];
            const double alpha =
                denom > 0 ? (t - knots[static_cast<std::size_t>(i)]) / denom : 0.0;
            dx[static_cast<std::size_t>(j)] = (1 - alpha) * dx[static_cast<std::size_t>(j) - 1] +
                                              alpha * dx[static_cast<std::size_t>(j)];
            dy[static_cast<std::size_t>(j)] = (1 - alpha) * dy[static_cast<std::size_t>(j) - 1] +
                                              alpha * dy[static_cast<std::size_t>(j)];
            dz[static_cast<std::size_t>(j)] = (1 - alpha) * dz[static_cast<std::size_t>(j) - 1] +
                                              alpha * dz[static_cast<std::size_t>(j)];
            dw[static_cast<std::size_t>(j)] = (1 - alpha) * dw[static_cast<std::size_t>(j) - 1] +
                                              alpha * dw[static_cast<std::size_t>(j)];
        }
    const double w0 = dw[static_cast<std::size_t>(p)];
    if (weighted && std::fabs(w0) > 1e-12)
        return Vec3{dx[static_cast<std::size_t>(p)] / w0, dy[static_cast<std::size_t>(p)] / w0,
                    dz[static_cast<std::size_t>(p)] / w0};
    return Vec3{dx[static_cast<std::size_t>(p)], dy[static_cast<std::size_t>(p)],
                dz[static_cast<std::size_t>(p)]};
}

std::vector<Vec3> SplineSample3(const std::vector<Vec3>& ctrl, const std::vector<double>& knots,
                                int degree, const std::vector<double>& weights, bool rational,
                                int steps_per_span) {
    std::vector<Vec3> pts;
    if (!NurbsCanEvaluate(degree, ctrl.size(), knots.size())) return pts;
    const int m = static_cast<int>(knots.size()) - 1;
    const double u0 = knots[static_cast<std::size_t>(degree)];
    const double u1 = knots[static_cast<std::size_t>(m - degree)];
    if (!(u1 > u0)) return pts;
    bool weighted = rational && weights.size() == ctrl.size();
    for (double w : weights)
        if (!std::isfinite(w) || w <= 0.0) weighted = false;
    if (steps_per_span < 1) steps_per_span = 1;
    const int spans = m - degree - degree;
    const int total = spans * steps_per_span;
    Vec3 last{};
    bool first = true;
    for (int s = 0; s <= total; ++s) {
        const double t = u0 + (u1 - u0) * s / static_cast<double>(total);
        const Vec3 p = SplineDeBoor3(ctrl, weights, weighted, knots, degree, t);
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) continue;
        if (!first && std::fabs(p.x - last.x) < 1e-12 && std::fabs(p.y - last.y) < 1e-12 &&
            std::fabs(p.z - last.z) < 1e-12)
            continue;
        pts.push_back(p);
        last = p;
        first = false;
    }
    return pts;
}

}

Box3 Spline::Bounds() const {

    Box3 box;
    if (is_nurbs_branch_) {
        for (const auto& p : control_points_) box.Add(p);
    } else {
        for (const auto& p : fit_points_) box.Add(p);
    }
    return box;
}

bool Spline::HitTest(const Vec3& point, double tolerance) const {
    if (!(tolerance >= 0.0)) return false;

    if (is_nurbs_branch_ && NurbsCanEvaluate(degree_, control_points_.size(), knots_.size())) {
        const std::vector<Vec3> curve =
            SplineSample3(control_points_, knots_, degree_, weights_, rational_, 64);
        if (curve.size() >= 2) {
            for (std::size_t i = 0; i + 1 < curve.size(); ++i) {
                const Vec3& p0 = curve[i];
                const Vec3& p1 = curve[i + 1];
                const double dx = p1.x - p0.x;
                const double dy = p1.y - p0.y;
                const double len2 = dx * dx + dy * dy;
                double t = 0.0;
                if (len2 > 0.0) {
                    t = ((point.x - p0.x) * dx + (point.y - p0.y) * dy) / len2;
                    t = std::clamp(t, 0.0, 1.0);
                }
                const double cx = p0.x + t * dx;
                const double cy = p0.y + t * dy;
                const double ex = point.x - cx;
                const double ey = point.y - cy;
                if (ex * ex + ey * ey > tolerance * tolerance) continue;
                const double cz = p0.z + t * (p1.z - p0.z);
                if (std::abs(point.z - cz) <= tolerance) return true;
            }
            return false;
        }
    }

    const std::vector<Vec3>& pts = is_nurbs_branch_ ? control_points_ : fit_points_;
    if (pts.size() < 2) {
        if (pts.empty()) return false;
        const double dx = point.x - pts[0].x;
        const double dy = point.y - pts[0].y;
        const double dz = point.z - pts[0].z;
        return std::sqrt(dx * dx + dy * dy + dz * dz) <= tolerance;
    }
    for (std::size_t i = 0; i + 1 < pts.size(); ++i) {

        if (std::abs(point.z - pts[i].z) > tolerance) continue;
        if (DistancePointToSegment(point.Xy(), pts[i].Xy(), pts[i + 1].Xy()) <= tolerance)
            return true;
    }
    return false;
}

std::vector<Grip> Spline::Grips() const {
    std::vector<Grip> grips;
    const std::vector<Vec3>& pts = is_nurbs_branch_ ? control_points_ : fit_points_;
    const char* role = is_nurbs_branch_ ? "ctrl" : "fit";
    for (std::size_t i = 0; i < pts.size(); ++i) {
        grips.push_back(Grip{static_cast<std::uint32_t>(i), pts[i],
                             std::string(role) + "[" + std::to_string(i) + "]"});
    }
    return grips;
}

EditStatus Spline::MoveGrip(std::uint32_t index, const Vec3& to) {
    std::vector<Vec3>& pts = is_nurbs_branch_ ? control_points_ : fit_points_;
    if (index >= pts.size()) {
        return EditStatus::Fail("Spline 把子序号越界（共 " + std::to_string(pts.size()) + " 枚）");
    }
    pts[index] = to;
    MarkModelEdited();
    return EditStatus::Success();
}

EditStatus Spline::Translate(const Vec3& delta) {
    for (auto& p : control_points_) {
        p.x += delta.x;
        p.y += delta.y;
        p.z += delta.z;
    }
    for (auto& p : fit_points_) {
        p.x += delta.x;
        p.y += delta.y;
        p.z += delta.z;
    }
    MarkModelEdited();
    return EditStatus::Success();
}

std::string Spline::Describe() const {
    std::ostringstream os;
    os << "Spline h=0x" << std::hex << std::uppercase << HandleId() << std::dec << " deg="
       << degree_ << ' ' << (is_nurbs_branch_ ? "NURBS" : "拟合") << " 支";
    return os.str();
}

std::vector<edit::PropertyRow> Spline::CustomProperties() const {
    const auto& pts = is_nurbs_branch_ ? control_points_ : fit_points_;
    return {edit::NumberRow("几何",
                           is_nurbs_branch_ ? "controlPointCount" : "fitPointCount",
                           std::to_string(pts.size()), true),
            edit::NumberRow("几何", "degree", std::to_string(degree_)),
            edit::BoolRow("几何", "rational", rational_ ? "是" : "否", true),
            edit::BoolRow("几何", "closed", closed_ ? "1" : "0"),
            edit::BoolRow("几何", "periodic", periodic_ ? "1" : "0")};
}

EditStatus Spline::Apply(const edit::EditCommand& command) {

    if (command.kind == edit::EditCommandKind::kSetScalar &&
        IsCommonScalarKey(command.key))
        return Entity::Apply(command);

    using K = edit::EditCommandKind;
    if (command.kind != K::kSetScalar) return Entity::Apply(command);
    if (command.key == "closed") {
        SetClosed(command.scalar != 0.0);
        MarkModelEdited();
        return EditStatus::Success();
    }
    if (command.key == "periodic") {

        if (command.scalar != 0.0 && !closed_)
            return EditStatus::Fail("周期样条必须已闭合（先置 closed）");
        SetPeriodic(command.scalar != 0.0);
        return EditStatus::Success();
    }
    if (command.key == "degree") {

        if (command.scalar < 1.0 || command.scalar != static_cast<double>(static_cast<int>(command.scalar)))
            return EditStatus::Fail("阶数必须是正整数");
        SetDegree(static_cast<std::int32_t>(command.scalar));
        return EditStatus::Success();
    }

    if (command.key == "fitPoint.x" || command.key == "fitPoint.y" ||
        command.key == "fitPoint.z") {
        if (!std::isfinite(command.scalar))
            return EditStatus::Fail("样条曲线拟合点坐标必须是有限数");
        if (fit_points_.empty())
            return EditStatus::Fail("样条曲线没有拟合点");
        Vec3 p = fit_points_[0];
        if (command.key == "fitPoint.x") p.x = command.scalar;
        else if (command.key == "fitPoint.y") p.y = command.scalar;
        else p.z = command.scalar;
        fit_points_[0] = p;
        MarkModelEdited();
        return EditStatus::Success();
    }
    if (command.key == "knotParam") {
        const int k = static_cast<int>(command.scalar);
        if (!std::isfinite(command.scalar) || command.scalar != static_cast<double>(k) ||
            (k != 0 && k != 1 && k != 2))
            return EditStatus::Fail("样条曲线节点参数化必须是 0（弦）/1（平方根）/2（统一）");
        SetKnotParam(k);
        MarkModelEdited();
        return EditStatus::Success();
    }
    if (command.key == "beginTangent.x" || command.key == "beginTangent.y" ||
        command.key == "beginTangent.z") {
        if (!std::isfinite(command.scalar))
            return EditStatus::Fail("样条曲线起点切向矢量必须是有限数");
        Vec3 t = begin_tangent_;
        if (command.key == "beginTangent.x") t.x = command.scalar;
        else if (command.key == "beginTangent.y") t.y = command.scalar;
        else t.z = command.scalar;
        SetBeginTangent(t);
        MarkModelEdited();
        return EditStatus::Success();
    }
    if (command.key == "endTangent.x" || command.key == "endTangent.y" ||
        command.key == "endTangent.z") {
        if (!std::isfinite(command.scalar))
            return EditStatus::Fail("样条曲线端点切向矢量必须是有限数");
        Vec3 t = end_tangent_;
        if (command.key == "endTangent.x") t.x = command.scalar;
        else if (command.key == "endTangent.y") t.y = command.scalar;
        else t.z = command.scalar;
        SetEndTangent(t);
        MarkModelEdited();
        return EditStatus::Success();
    }
    if (command.key == "fitTol") {
        if (!std::isfinite(command.scalar) || command.scalar < 0.0)
            return EditStatus::Fail("样条曲线拟合公差必须是非负数");
        SetFitTolerance(command.scalar);
        MarkModelEdited();
        return EditStatus::Success();
    }
    return EditStatus::Fail("SPLINE 不认识数值键: " + command.key);
}

EditStatus Spline::Transform(const Matrix2d& m) {

    std::vector<Vec3> cps;
    cps.reserve(control_points_.size());
    for (const auto& p : control_points_) cps.push_back(m.Apply(p));
    SetControlPoints(std::move(cps));
    std::vector<Vec3> fps;
    fps.reserve(fit_points_.size());
    for (const auto& p : fit_points_) fps.push_back(m.Apply(p));
    SetFitPoints(std::move(fps));
    return EditStatus::Success();
}

}
