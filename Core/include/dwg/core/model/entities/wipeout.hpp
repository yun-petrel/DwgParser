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
#include <vector>

#include "dwg/core/model/entity.hpp"
#include "dwg/core/model/entity_visitor.hpp"

namespace dwg::core {

class Wipeout final : public Entity {
public:

    [[nodiscard]] GeometryKind GeometryKindOf() const noexcept override {
        return GeometryKind::kArea;
    }

    explicit Wipeout(EntityHandle handle = 0) noexcept
        : Entity(handle, EntityType::kWipeout) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] std::int32_t ClassVersion() const noexcept { return class_version_; }
    void SetClassVersion(std::int32_t v) noexcept { class_version_ = v; }

    [[nodiscard]] Vec3 InsertPoint() const noexcept { return insert_point_; }
    void SetInsertPoint(const Vec3& v) {
        insert_point_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] Vec3 UVector() const noexcept { return u_vector_; }
    void SetUVector(const Vec3& v) {
        u_vector_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] Vec3 VVector() const noexcept { return v_vector_; }
    void SetVVector(const Vec3& v) {
        v_vector_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] double ImageWidth() const noexcept { return image_width_; }
    void SetImageWidth(double v) {
        image_width_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] double ImageHeight() const noexcept { return image_height_; }
    void SetImageHeight(double v) {
        image_height_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] std::uint64_t ImageDefHandle() const noexcept { return image_def_handle_; }
    void SetImageDefHandle(std::uint64_t h) noexcept { image_def_handle_ = h; }

    [[nodiscard]] std::uint64_t ImageDefReactorHandle() const noexcept {
        return image_def_reactor_handle_;
    }
    void SetImageDefReactorHandle(std::uint64_t h) noexcept { image_def_reactor_handle_ = h; }

    [[nodiscard]] bool HasInlineHandles() const noexcept { return has_inline_handles_; }
    void SetHasInlineHandles(bool v) noexcept { has_inline_handles_ = v; }

    [[nodiscard]] std::int16_t DisplayProps() const noexcept { return display_props_; }
    void SetDisplayProps(std::int16_t v) {
        display_props_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] bool Clipping() const noexcept { return clipping_; }
    void SetClipping(bool v) {
        clipping_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] std::uint8_t Brightness() const noexcept { return brightness_; }
    void SetBrightness(std::uint8_t v) {
        brightness_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] std::uint8_t Contrast() const noexcept { return contrast_; }
    void SetContrast(std::uint8_t v) {
        contrast_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] std::uint8_t Fade() const noexcept { return fade_; }
    void SetFade(std::uint8_t v) {
        fade_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] bool ClipMode() const noexcept { return clip_mode_; }
    void SetClipMode(bool v) noexcept { clip_mode_ = v; }

    [[nodiscard]] std::int16_t ClipBoundaryType() const noexcept { return clip_boundary_type_; }
    void SetClipBoundaryType(std::int16_t v) noexcept { clip_boundary_type_ = v; }

    [[nodiscard]] const std::vector<Vec2>& ClipVertices() const noexcept { return clip_vertices_; }
    std::vector<Vec2>& MutableClipVertices() { return clip_vertices_; }

    [[nodiscard]] bool IsRectangular() const noexcept { return clip_boundary_type_ == 1; }

    [[nodiscard]] bool ShowImage() const noexcept { return (display_props_ & 0x1) != 0; }

    [[nodiscard]] bool UsesClippingBoundary() const noexcept {
        return (display_props_ & 0x4) != 0;
    }

    [[nodiscard]] bool Degenerate() const noexcept;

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
    std::int32_t class_version_ = 0;
    Vec3 insert_point_{};
    Vec3 u_vector_{1.0, 0.0, 0.0};
    Vec3 v_vector_{0.0, 1.0, 0.0};
    double image_width_ = 0.0;
    double image_height_ = 0.0;
    std::uint64_t image_def_handle_ = 0;
    std::uint64_t image_def_reactor_handle_ = 0;
    bool has_inline_handles_ = true;
    std::int16_t display_props_ = 0;
    bool clipping_ = false;
    std::uint8_t brightness_ = 50;
    std::uint8_t contrast_ = 50;
    std::uint8_t fade_ = 0;
    bool clip_mode_ = false;
    std::int16_t clip_boundary_type_ = 0;
    std::vector<Vec2> clip_vertices_;
};

}
