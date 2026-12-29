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

class Face3d final : public Entity {
public:
    explicit Face3d(EntityHandle handle = 0) noexcept : Entity(handle, EntityType::kFace3d) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] const std::array<Vec3, 4>& Corners() const noexcept { return corners_; }

    void SetCorners(const std::array<Vec3, 4>& cs) {
        corners_ = cs;
        MarkModelEdited();
    }

    [[nodiscard]] bool CornerZIsZero() const noexcept { return corner_z_is_zero_; }
    void SetCornerZIsZero(bool v) noexcept { corner_z_is_zero_ = v; }

    [[nodiscard]] bool InvisFlagsAbsent() const noexcept { return invis_flags_absent_; }
    void SetInvisFlagsAbsent(bool v) noexcept { invis_flags_absent_ = v; }

    [[nodiscard]] std::int16_t InvisFlags() const noexcept { return invis_flags_; }
    void SetInvisFlags(std::int16_t v) { invis_flags_ = v; }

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
    std::array<Vec3, 4> corners_{};
    bool corner_z_is_zero_ = false;
    bool invis_flags_absent_ = false;
    std::int16_t invis_flags_ = 0;
};

}
