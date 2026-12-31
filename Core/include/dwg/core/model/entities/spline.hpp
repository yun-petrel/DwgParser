// DwgParser - Copyright (C) 2026 yun-petrel
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as published
// by the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.
//
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <vector>

#include "dwg/core/model/entity.hpp"
#include "dwg/core/model/entity_visitor.hpp"

namespace dwg::core {

[[nodiscard]] bool FitSplineCubicCurve(const std::vector<Vec3>& fit_points,
                                       const Vec3& begin_tangent,
                                       const Vec3& end_tangent,
                                       std::vector<Vec3>* out_ctrl,
                                       std::vector<double>* out_knots);

class Spline final : public Entity {
public:
    explicit Spline(EntityHandle handle = 0) noexcept : Entity(handle, EntityType::kSpline) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] GeometryKind GeometryKindOf() const noexcept override {
        return GeometryKind::kPointRun;
    }

    [[nodiscard]] std::int32_t Scenario() const noexcept { return scenario_; }
    void SetScenario(std::int32_t v) noexcept { scenario_ = v; }

    [[nodiscard]] std::int32_t Degree() const noexcept { return degree_; }
    void SetDegree(std::int32_t v) noexcept { degree_ = v; }

    [[nodiscard]] std::int32_t Flags1() const noexcept { return flags1_; }
    void SetFlags1(std::int32_t v) noexcept { flags1_ = v; }

    [[nodiscard]] std::int32_t KnotParam() const noexcept { return knot_param_; }
    void SetKnotParam(std::int32_t v) noexcept { knot_param_ = v; }

    [[nodiscard]] bool IsNurbsBranch() const noexcept { return is_nurbs_branch_; }
    void SetIsNurbsBranch(bool v) noexcept { is_nurbs_branch_ = v; }

    [[nodiscard]] bool Rational() const noexcept { return rational_; }
    void SetRational(bool v) noexcept { rational_ = v; }

    [[nodiscard]] bool Closed() const noexcept { return closed_; }
    void SetClosed(bool v) noexcept { closed_ = v; }

    [[nodiscard]] bool Periodic() const noexcept { return periodic_; }
    void SetPeriodic(bool v) noexcept { periodic_ = v; }

    [[nodiscard]] const std::vector<double>& Knots() const noexcept { return knots_; }
    void SetKnots(std::vector<double> k) { knots_ = std::move(k); }

    [[nodiscard]] const std::vector<Vec3>& ControlPoints() const noexcept {
        return control_points_;
    }
    void SetControlPoints(std::vector<Vec3> pts) { control_points_ = std::move(pts); }

    [[nodiscard]] const std::vector<double>& Weights() const noexcept { return weights_; }
    void SetWeights(std::vector<double> w) { weights_ = std::move(w); }

    [[nodiscard]] const std::vector<Vec3>& FitPoints() const noexcept { return fit_points_; }
    void SetFitPoints(std::vector<Vec3> pts) { fit_points_ = std::move(pts); }

    [[nodiscard]] double FitTolerance() const noexcept { return fit_tol_; }
    void SetFitTolerance(double v) { fit_tol_ = v; }

    [[nodiscard]] double KnotTolerance() const noexcept { return knot_tol_; }
    void SetKnotTolerance(double v) { knot_tol_ = v; }

    [[nodiscard]] double ControlTolerance() const noexcept { return ctrl_tol_; }
    void SetControlTolerance(double v) { ctrl_tol_ = v; }

    [[nodiscard]] Vec3 BeginTangent() const noexcept { return begin_tangent_; }
    void SetBeginTangent(const Vec3& v) { begin_tangent_ = v; }

    [[nodiscard]] Vec3 EndTangent() const noexcept { return end_tangent_; }
    void SetEndTangent(const Vec3& v) { end_tangent_ = v; }

    [[nodiscard]] bool TrySampleCurve(int steps_per_span, std::vector<Vec3>* out) const;

    [[nodiscard]] bool FitCurveControlPoints(std::vector<Vec3>* ctrl,
                                             std::vector<double>* knots) const;

    [[nodiscard]] Box3 Bounds() const override;
    [[nodiscard]] bool HitTest(const Vec3& point, double tolerance) const override;
    [[nodiscard]] std::vector<Grip> Grips() const override;
    EditStatus MoveGrip(std::uint32_t index, const Vec3& to) override;
    EditStatus Translate(const Vec3& delta) override;
    EditStatus Transform(const Matrix2d& m) override;
    [[nodiscard]] std::vector<edit::PropertyRow> CustomProperties() const override;
    EditStatus Apply(const edit::EditCommand& command) override;
    [[nodiscard]] std::string Describe() const override;

private:
    std::int32_t scenario_ = 0;
    std::int32_t degree_ = 3;
    std::int32_t flags1_ = 0;
    std::int32_t knot_param_ = 0;
    bool is_nurbs_branch_ = false;
    bool rational_ = false;
    bool closed_ = false;
    bool periodic_ = false;
    std::vector<double> knots_;
    std::vector<Vec3> control_points_;
    std::vector<double> weights_;
    std::vector<Vec3> fit_points_;
    double fit_tol_ = 0.0;
    double knot_tol_ = 0.0;
    double ctrl_tol_ = 0.0;
    Vec3 begin_tangent_{};
    Vec3 end_tangent_{};
};

}
