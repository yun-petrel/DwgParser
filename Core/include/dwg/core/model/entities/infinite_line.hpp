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

class InfiniteLineBase : public Entity {
public:
    InfiniteLineBase(EntityHandle handle, EntityType type) noexcept : Entity(handle, type) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] Vec3 Point() const noexcept { return point_; }
    void SetPoint(const Vec3& p) {
        point_ = p;
        MarkModelEdited();
    }

    [[nodiscard]] Vec3 Direction() const noexcept { return direction_; }
    void SetDirection(const Vec3& v) {
        direction_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] Box3 Bounds() const override;
    EditStatus Translate(const Vec3& delta) override;
    EditStatus Transform(const Matrix2d& m) override;
    [[nodiscard]] std::vector<edit::PropertyRow> CustomProperties() const override;
    EditStatus Apply(const edit::EditCommand& command) override;

protected:
    Vec3 point_{};
    Vec3 direction_{1.0, 0.0, 0.0};
};

class Ray final : public InfiniteLineBase {
public:
    explicit Ray(EntityHandle handle = 0) noexcept : InfiniteLineBase(handle, EntityType::kRay) {}

    [[nodiscard]] bool HitTest(const Vec3& point, double tolerance) const override;
    [[nodiscard]] std::vector<Grip> Grips() const override;
    EditStatus MoveGrip(std::uint32_t index, const Vec3& to) override;
    [[nodiscard]] std::string Describe() const override;
};

class XLine final : public InfiniteLineBase {
public:
    explicit XLine(EntityHandle handle = 0) noexcept
        : InfiniteLineBase(handle, EntityType::kXLine) {}

    [[nodiscard]] bool HitTest(const Vec3& point, double tolerance) const override;
    [[nodiscard]] std::vector<Grip> Grips() const override;
    EditStatus MoveGrip(std::uint32_t index, const Vec3& to) override;
    [[nodiscard]] std::string Describe() const override;
};

}
