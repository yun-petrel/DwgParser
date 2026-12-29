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

#include <cstdint>
#include <string>

#include "dwg/core/model/entity.hpp"
#include "dwg/core/model/entity_visitor.hpp"

namespace dwg::core {

class Tolerance final : public Entity {
public:
    explicit Tolerance(EntityHandle handle = 0) noexcept
        : Entity(handle, EntityType::kTolerance) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] GeometryKind GeometryKindOf() const noexcept override {
        return GeometryKind::kTable;
    }

    [[nodiscard]] Vec2 Insertion() const noexcept { return insertion_; }
    void SetInsertion(const Vec2& p) {
        insertion_ = p;
        MarkModelEdited();
    }

    [[nodiscard]] double Elevation() const noexcept { return elevation_; }
    void SetElevation(double v) {
        elevation_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] Vec3 Direction() const noexcept { return direction_; }
    void SetDirection(const Vec3& v) {
        direction_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] Vec3 Normal() const noexcept { return normal_; }
    void SetNormal(const Vec3& v) {
        normal_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] const std::string& Content() const noexcept { return content_; }
    void SetContent(std::string v) {
        content_ = std::move(v);
        MarkModelEdited();
    }

    [[nodiscard]] EntityHandle StyleHandle() const noexcept { return style_handle_; }
    void SetStyleHandle(EntityHandle h) noexcept { style_handle_ = h; }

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
    Vec2 insertion_{};
    double elevation_ = 0.0;
    Vec3 direction_{1.0, 0.0, 0.0};
    Vec3 normal_{0.0, 0.0, 1.0};
    std::string content_;
    EntityHandle style_handle_ = 0;
};

}
