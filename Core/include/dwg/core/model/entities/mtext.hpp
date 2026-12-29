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

#include <string>

#include "dwg/core/model/entity.hpp"
#include "dwg/core/model/entity_visitor.hpp"

namespace dwg::core {

class MText final : public Entity {
public:
    explicit MText(EntityHandle handle = 0) noexcept : Entity(handle, EntityType::kMText) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    void Accept(MutableEntityVisitor& visitor) override { visitor.Visit(*this); }

    [[nodiscard]] GeometryKind GeometryKindOf() const noexcept override {
        return GeometryKind::kTextual;
    }

    [[nodiscard]] const std::string& Value() const noexcept { return value_; }
    void SetValue(std::string v) {
        value_ = std::move(v);
        MarkModelEdited();
    }

    [[nodiscard]] Vec3 Insertion() const noexcept { return insertion_; }
    void SetInsertion(const Vec3& p) {
        insertion_ = p;
        MarkModelEdited();
    }

    [[nodiscard]] double Height() const noexcept { return height_; }
    void SetHeight(double v) {
        height_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] double RectWidth() const noexcept { return rect_width_; }
    void SetRectWidth(double v) {
        rect_width_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] double RectHeight() const noexcept { return rect_height_; }
    void SetRectHeight(double v) {
        rect_height_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] std::int16_t Attachment() const noexcept { return attachment_; }
    void SetAttachment(std::int16_t v) {
        attachment_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] EntityHandle StyleHandle() const noexcept { return style_handle_; }
    void SetStyleHandle(EntityHandle h) noexcept { style_handle_ = h; }

    [[nodiscard]] bool HasAnnotativeBlock() const noexcept { return has_annotative_block_; }
    void SetHasAnnotativeBlock(bool v) noexcept { has_annotative_block_ = v; }

    [[nodiscard]] std::int16_t FlowDirection() const noexcept { return flow_dir_; }
    void SetFlowDirection(std::int16_t v) {
        flow_dir_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] double ExtentsWidth() const noexcept { return extents_width_; }
    void SetExtentsWidth(double v) {
        extents_width_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] double ExtentsHeight() const noexcept { return extents_height_; }
    void SetExtentsHeight(double v) {
        extents_height_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] std::int16_t LineSpacingStyle() const noexcept { return linespace_style_; }
    void SetLineSpacingStyle(std::int16_t v) { linespace_style_ = v; }

    [[nodiscard]] double LineSpacingFactor() const noexcept { return linespace_factor_; }
    void SetLineSpacingFactor(double v) { linespace_factor_ = v; }

    [[nodiscard]] Vec3 Extrusion() const noexcept { return extrusion_; }
    void SetExtrusion(const Vec3& v) {
        extrusion_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] Vec3 XAxisDirection() const noexcept { return x_axis_dir_; }
    void SetXAxisDirection(const Vec3& v) {
        x_axis_dir_ = v;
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
    [[nodiscard]] std::string Describe() const override;

private:
    std::string value_;
    Vec3 insertion_{};
    double height_ = 0.0;
    double rect_width_ = 0.0;
    double rect_height_ = 0.0;
    std::int16_t attachment_ = 1;
    std::int16_t flow_dir_ = 5;
    double extents_width_ = 0.0;
    double extents_height_ = 0.0;
    std::int16_t linespace_style_ = 1;
    double linespace_factor_ = 1.0;
    Vec3 extrusion_{0.0, 0.0, 1.0};
    Vec3 x_axis_dir_{1.0, 0.0, 0.0};
    EntityHandle style_handle_ = 0;
    bool has_annotative_block_ = false;
};

}
