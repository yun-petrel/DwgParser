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

#include "dwg/core/model/entity.hpp"
#include "dwg/core/model/entity_visitor.hpp"

namespace dwg::core {

class Polyline2d final : public Entity {
public:

    [[nodiscard]] GeometryKind GeometryKindOf() const noexcept override {
        return GeometryKind::kPointRun;
    }

    explicit Polyline2d(EntityHandle handle = 0) noexcept
        : Entity(handle, EntityType::kPolyline2d) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] bool Closed() const noexcept { return closed_; }
    void SetClosed(bool v) {
        closed_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] bool PlineGen() const noexcept { return pline_gen_; }
    void SetPlineGen(bool v) { pline_gen_ = v; }

    [[nodiscard]] std::int16_t CurveType() const noexcept { return curve_type_; }
    void SetCurveType(std::int16_t v) { curve_type_ = v; }

    [[nodiscard]] double StartWidth() const noexcept { return start_width_; }
    void SetStartWidth(double v) { start_width_ = v; }

    [[nodiscard]] double EndWidth() const noexcept { return end_width_; }
    void SetEndWidth(double v) { end_width_ = v; }

    [[nodiscard]] double Thickness() const noexcept { return thickness_; }
    void SetThickness(double v) { thickness_ = v; }

    [[nodiscard]] double Elevation() const noexcept { return elevation_; }
    void SetElevation(double v) { elevation_ = v; }

    [[nodiscard]] double ExtrusionZ() const noexcept { return extrusion_z_; }
    void SetExtrusionZ(double v) { extrusion_z_ = v; }

    [[nodiscard]] std::int32_t NumOwned() const noexcept { return num_owned_; }
    void SetNumOwned(std::int32_t v) { num_owned_ = v; }

    [[nodiscard]] std::int16_t RawFlag() const noexcept { return raw_flag_; }
    void SetRawFlag(std::int16_t v) noexcept { raw_flag_ = v; }

    [[nodiscard]] Box3 Bounds() const override;
    [[nodiscard]] bool HitTest(const Vec3& point, double tolerance) const override;
    EditStatus Translate(const Vec3& delta) override;
    EditStatus Transform(const Matrix2d& m) override;
    [[nodiscard]] std::vector<edit::PropertyRow> CustomProperties() const override;
    EditStatus Apply(const edit::EditCommand& command) override;
    [[nodiscard]] std::string Describe() const override;

private:
    bool closed_ = false;
    bool pline_gen_ = false;
    std::int16_t curve_type_ = 0;
    double start_width_ = 0.0;
    double end_width_ = 0.0;
    double thickness_ = 0.0;
    double elevation_ = 0.0;
    double extrusion_z_ = 1.0;
    std::int32_t num_owned_ = 0;
    std::int16_t raw_flag_ = 0;
};

class Vertex2d final : public Entity {
public:
    explicit Vertex2d(EntityHandle handle = 0) noexcept
        : Entity(handle, EntityType::kVertex2d) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] Vec3 Position() const noexcept { return position_; }
    void SetPosition(const Vec3& p) {
        position_ = p;
        MarkModelEdited();
    }

    [[nodiscard]] double StartWidth() const noexcept { return start_width_; }
    void SetStartWidth(double v) { start_width_ = v; }

    [[nodiscard]] double EndWidth() const noexcept { return end_width_; }
    void SetEndWidth(double v) { end_width_ = v; }

    [[nodiscard]] double Bulge() const noexcept { return bulge_; }
    void SetBulge(double v) {
        bulge_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] double TangentDirection() const noexcept { return tangent_dir_; }
    void SetTangentDirection(double v) { tangent_dir_ = v; }

    [[nodiscard]] std::uint8_t Flag() const noexcept { return flag_; }
    void SetFlag(std::uint8_t v) { flag_ = v; }

    [[nodiscard]] Box3 Bounds() const override;
    [[nodiscard]] bool HitTest(const Vec3& point, double tolerance) const override;
    [[nodiscard]] std::vector<Grip> Grips() const override;
    EditStatus MoveGrip(std::uint32_t index, const Vec3& to) override;
    EditStatus Translate(const Vec3& delta) override;
    [[nodiscard]] std::string Describe() const override;

private:
    Vec3 position_{};
    double start_width_ = -1.0;
    double end_width_ = -1.0;
    double bulge_ = 0.0;
    double tangent_dir_ = 0.0;
    std::uint8_t flag_ = 0;
};

}
