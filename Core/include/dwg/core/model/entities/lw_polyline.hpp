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

class LwPolyline final : public Entity {
public:

    [[nodiscard]] GeometryKind GeometryKindOf() const noexcept override {
        return GeometryKind::kPointRun;
    }

    explicit LwPolyline(EntityHandle handle = 0) noexcept
        : Entity(handle, EntityType::kLwPolyline) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] const std::vector<Vec2>& Points() const noexcept { return points_; }

    EditStatus SetPoints(std::vector<Vec2> pts);

    [[nodiscard]] const std::vector<double>& Bulges() const noexcept { return bulges_; }
    void SetBulges(std::vector<double> b) { bulges_ = std::move(b); }

    [[nodiscard]] const std::vector<double>& VertexStartWidths() const noexcept {
        return vertex_start_widths_;
    }
    void SetVertexStartWidths(std::vector<double> w) { vertex_start_widths_ = std::move(w); }

    [[nodiscard]] const std::vector<double>& VertexEndWidths() const noexcept {
        return vertex_end_widths_;
    }
    void SetVertexEndWidths(std::vector<double> w) { vertex_end_widths_ = std::move(w); }

    [[nodiscard]] const std::vector<std::int32_t>& VertexIds() const noexcept {
        return vertex_ids_;
    }
    void SetVertexIds(std::vector<std::int32_t> ids) { vertex_ids_ = std::move(ids); }

    [[nodiscard]] bool Closed() const noexcept { return closed_; }
    void SetClosed(bool v) {
        closed_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] bool PlineGen() const noexcept { return pline_gen_; }
    void SetPlineGen(bool v) { pline_gen_ = v; }

    [[nodiscard]] double ConstantWidth() const noexcept { return constant_width_; }
    void SetConstantWidth(double v) {
        constant_width_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] double Elevation() const noexcept { return elevation_; }
    void SetElevation(double v) {
        elevation_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] double Thickness() const noexcept { return thickness_; }
    void SetThickness(double v) {
        thickness_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] double ExtrusionZ() const noexcept { return extrusion_z_; }
    void SetExtrusionZ(double v) {
        extrusion_z_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] std::int16_t RawFlag() const noexcept { return raw_flag_; }
    void SetRawFlag(std::int16_t v) noexcept { raw_flag_ = v; }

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
    std::vector<Vec2> points_;
    std::vector<double> bulges_;
    std::vector<double> vertex_start_widths_;
    std::vector<double> vertex_end_widths_;
    std::vector<std::int32_t> vertex_ids_;
    bool closed_ = false;
    bool pline_gen_ = false;
    double constant_width_ = 0.0;
    double elevation_ = 0.0;
    double thickness_ = 0.0;
    double extrusion_z_ = 1.0;
    std::int16_t raw_flag_ = 0;
};

}
