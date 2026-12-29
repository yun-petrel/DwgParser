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

class Leader final : public Entity {
public:
    explicit Leader(EntityHandle handle = 0) noexcept : Entity(handle, EntityType::kLeader) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] const std::vector<Vec3>& Points() const noexcept { return points_; }
    void SetPoints(std::vector<Vec3> pts) { points_ = std::move(pts); }

    [[nodiscard]] std::int16_t AnnotType() const noexcept { return annot_type_; }
    void SetAnnotType(std::int16_t v) { annot_type_ = v; }

    [[nodiscard]] std::int16_t PathType() const noexcept { return path_type_; }
    void SetPathType(std::int16_t v) { path_type_ = v; }

    [[nodiscard]] Vec3 Origin() const noexcept { return origin_; }
    void SetOrigin(const Vec3& v) { origin_ = v; }

    [[nodiscard]] Vec3 Extrusion() const noexcept { return extrusion_; }
    void SetExtrusion(const Vec3& v) { extrusion_ = v; }

    [[nodiscard]] Vec3 XDirection() const noexcept { return x_direction_; }
    void SetXDirection(const Vec3& v) { x_direction_ = v; }

    [[nodiscard]] Vec3 InsertionOffset() const noexcept { return insertion_offset_; }
    void SetInsertionOffset(const Vec3& v) { insertion_offset_ = v; }

    [[nodiscard]] Vec3 EndPointProjection() const noexcept { return end_pt_projection_; }
    void SetEndPointProjection(const Vec3& v) { end_pt_projection_ = v; }

    [[nodiscard]] double BoxHeight() const noexcept { return box_height_; }
    void SetBoxHeight(double v) { box_height_ = v; }

    [[nodiscard]] double BoxWidth() const noexcept { return box_width_; }
    void SetBoxWidth(double v) { box_width_ = v; }

    [[nodiscard]] bool HooklineDir() const noexcept { return hookline_dir_; }
    void SetHooklineDir(bool v) { hookline_dir_ = v; }

    [[nodiscard]] bool ArrowheadOn() const noexcept { return arrowhead_on_; }
    void SetArrowheadOn(bool v) { arrowhead_on_ = v; }

    [[nodiscard]] std::int16_t ArrowheadType() const noexcept { return arrowhead_type_; }
    void SetArrowheadType(std::int16_t v) { arrowhead_type_ = v; }

    [[nodiscard]] bool UnknownBit1() const noexcept { return unknown_bit1_; }
    void SetUnknownBit1(bool v) { unknown_bit1_ = v; }

    [[nodiscard]] bool TailUnknownBit4() const noexcept { return tail_unknown_bit4_; }
    void SetTailUnknownBit4(bool v) { tail_unknown_bit4_ = v; }
    [[nodiscard]] bool TailUnknownBit5() const noexcept { return tail_unknown_bit5_; }
    void SetTailUnknownBit5(bool v) { tail_unknown_bit5_ = v; }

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
    std::vector<Vec3> points_;
    std::int16_t annot_type_ = 0;
    std::int16_t path_type_ = 0;
    Vec3 origin_{};
    Vec3 extrusion_{0.0, 0.0, 1.0};
    Vec3 x_direction_{1.0, 0.0, 0.0};
    Vec3 insertion_offset_{};
    Vec3 end_pt_projection_{};
    double box_height_ = 0.0;
    double box_width_ = 0.0;
    bool hookline_dir_ = false;
    bool arrowhead_on_ = false;
    std::int16_t arrowhead_type_ = 0;
    bool unknown_bit1_ = false;
    bool tail_unknown_bit4_ = false;
    bool tail_unknown_bit5_ = false;
    EntityHandle style_handle_ = 0;
};

}
