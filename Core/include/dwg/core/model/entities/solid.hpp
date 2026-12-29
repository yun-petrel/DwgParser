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

#include <array>

#include "dwg/core/model/entity.hpp"
#include "dwg/core/model/entity_visitor.hpp"

namespace dwg::core {

class SolidBase : public Entity {
public:

    [[nodiscard]] GeometryKind GeometryKindOf() const noexcept override {
        return GeometryKind::kArea;
    }

    SolidBase(EntityHandle handle, EntityType type) noexcept : Entity(handle, type) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] const std::array<Vec2, 4>& Corners() const noexcept { return corners_; }

    void SetCorners(const std::array<Vec2, 4>& cs) {
        corners_ = cs;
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

    [[nodiscard]] Vec3 Extrusion() const noexcept { return extrusion_; }
    void SetExtrusion(const Vec3& v) {
        extrusion_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] Box3 Bounds() const override;
    [[nodiscard]] bool HitTest(const Vec3& point, double tolerance) const override;
    [[nodiscard]] std::vector<Grip> Grips() const override;
    EditStatus MoveGrip(std::uint32_t index, const Vec3& to) override;
    EditStatus Translate(const Vec3& delta) override;
    EditStatus Transform(const Matrix2d& m) override;
    [[nodiscard]] std::vector<edit::PropertyRow> CustomProperties() const override;
    EditStatus Apply(const edit::EditCommand& command) override;

protected:
    std::array<Vec2, 4> corners_{};
    double elevation_ = 0.0;
    double thickness_ = 0.0;
    Vec3 extrusion_{0.0, 0.0, 1.0};
};

class Solid final : public SolidBase {
public:
    explicit Solid(EntityHandle handle = 0) noexcept : SolidBase(handle, EntityType::kSolid) {}
    [[nodiscard]] std::string Describe() const override;
};

class Trace final : public SolidBase {
public:
    explicit Trace(EntityHandle handle = 0) noexcept : SolidBase(handle, EntityType::kTrace) {}
    [[nodiscard]] std::string Describe() const override;
};

}
