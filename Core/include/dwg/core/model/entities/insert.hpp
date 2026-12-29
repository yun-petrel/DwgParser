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

class Insert final : public Entity {
public:
    explicit Insert(EntityHandle handle = 0) noexcept : Entity(handle, EntityType::kInsert) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] Vec3 Position() const noexcept { return position_; }
    void SetPosition(const Vec3& p) {
        position_ = p;
        MarkModelEdited();
    }

    [[nodiscard]] double Rotation() const noexcept { return rotation_; }
    void SetRotation(double v) {
        rotation_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] double ScaleX() const noexcept { return scale_x_; }
    [[nodiscard]] double ScaleY() const noexcept { return scale_y_; }
    [[nodiscard]] double ScaleZ() const noexcept { return scale_z_; }

    void SetScale(double x, double y, double z) {
        scale_x_ = x;
        scale_y_ = y;
        scale_z_ = z;
        MarkModelEdited();
    }

    [[nodiscard]] Vec3 Extrusion() const noexcept { return extrusion_; }
    void SetExtrusion(const Vec3& v) {
        extrusion_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] bool HasAttributes() const noexcept { return has_attributes_; }
    void SetHasAttributes(bool v) noexcept { has_attributes_ = v; }

    [[nodiscard]] std::int32_t NumOwned() const noexcept { return num_owned_; }
    void SetNumOwned(std::int32_t v) noexcept { num_owned_ = v; }

    [[nodiscard]] bool IsMInsert() const noexcept { return is_minsert_; }
    void SetIsMInsert(bool v) noexcept { is_minsert_ = v; }

    [[nodiscard]] std::int16_t NumColumns() const noexcept { return num_cols_; }
    void SetNumColumns(std::int16_t v) { num_cols_ = v; }

    [[nodiscard]] std::int16_t NumRows() const noexcept { return num_rows_; }
    void SetNumRows(std::int16_t v) { num_rows_ = v; }

    [[nodiscard]] double ColumnSpacing() const noexcept { return col_spacing_; }
    void SetColumnSpacing(double v) { col_spacing_ = v; }

    [[nodiscard]] double RowSpacing() const noexcept { return row_spacing_; }
    void SetRowSpacing(double v) { row_spacing_ = v; }

    [[nodiscard]] std::uint64_t BlockHandle() const noexcept { return block_handle_; }
    void SetBlockHandle(std::uint64_t v) noexcept { block_handle_ = v; }

    [[nodiscard]] std::uint8_t ScaleFlagSource() const noexcept { return scale_flag_; }
    void SetScaleFlagSource(std::uint8_t v) noexcept { scale_flag_ = v; }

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
    Vec3 position_{};
    double rotation_ = 0.0;
    double scale_x_ = 1.0;
    double scale_y_ = 1.0;
    double scale_z_ = 1.0;
    Vec3 extrusion_{0.0, 0.0, 1.0};
    bool has_attributes_ = false;
    std::int32_t num_owned_ = 0;
    bool is_minsert_ = false;
    std::int16_t num_cols_ = 0;
    std::int16_t num_rows_ = 0;
    double col_spacing_ = 0.0;
    double row_spacing_ = 0.0;
    std::uint8_t scale_flag_ = 2;
    std::uint64_t block_handle_ = 0;
};

}
