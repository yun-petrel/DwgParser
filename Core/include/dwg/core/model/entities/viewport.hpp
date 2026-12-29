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

class Viewport final : public Entity {
public:
    explicit Viewport(EntityHandle handle = 0) noexcept
        : Entity(handle, EntityType::kViewport) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] Vec2 Center() const noexcept { return center_; }
    void SetCenter(const Vec2& p) {
        center_ = p;
        MarkModelEdited();
    }

    [[nodiscard]] double Elevation() const noexcept { return elevation_; }
    void SetElevation(double v) { elevation_ = v; }

    [[nodiscard]] double Width() const noexcept { return width_; }
    void SetWidth(double v) {
        width_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] double Height() const noexcept { return height_; }
    void SetHeight(double v) {
        height_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] Vec2 ViewTarget() const noexcept { return view_target_; }
    void SetViewTarget(const Vec2& v) { view_target_ = v; }
    [[nodiscard]] double ViewTargetZ() const noexcept { return view_target_z_; }
    void SetViewTargetZ(double v) { view_target_z_ = v; }

    [[nodiscard]] Vec2 ViewDirection() const noexcept { return view_direction_; }
    void SetViewDirection(const Vec2& v) { view_direction_ = v; }
    [[nodiscard]] double ViewDirectionZ() const noexcept { return view_direction_z_; }
    void SetViewDirectionZ(double v) { view_direction_z_ = v; }

    [[nodiscard]] double Twist() const noexcept { return twist_; }
    void SetTwist(double v) { twist_ = v; }

    [[nodiscard]] double ViewSize() const noexcept { return view_size_; }
    void SetViewSize(double v) { view_size_ = v; }

    [[nodiscard]] double LensLength() const noexcept { return lens_length_; }
    void SetLensLength(double v) { lens_length_ = v; }

    [[nodiscard]] double FrontClipZ() const noexcept { return front_clip_z_; }
    void SetFrontClipZ(double v) { front_clip_z_ = v; }

    [[nodiscard]] double BackClipZ() const noexcept { return back_clip_z_; }
    void SetBackClipZ(double v) { back_clip_z_ = v; }

    [[nodiscard]] double SnapAngle() const noexcept { return snap_angle_; }
    void SetSnapAngle(double v) { snap_angle_ = v; }

    [[nodiscard]] Vec2 ViewCenter() const noexcept { return view_center_; }
    void SetViewCenter(const Vec2& v) { view_center_ = v; }

    [[nodiscard]] Vec2 SnapBase() const noexcept { return snap_base_; }
    void SetSnapBase(const Vec2& v) { snap_base_ = v; }

    [[nodiscard]] Vec2 SnapUnit() const noexcept { return snap_unit_; }
    void SetSnapUnit(const Vec2& v) { snap_unit_ = v; }

    [[nodiscard]] Vec2 GridUnit() const noexcept { return grid_unit_; }
    void SetGridUnit(const Vec2& v) { grid_unit_ = v; }

    [[nodiscard]] std::int16_t CircleZoom() const noexcept { return circle_zoom_; }
    void SetCircleZoom(std::int16_t v) { circle_zoom_ = v; }

    [[nodiscard]] std::int16_t GridMajor() const noexcept { return grid_major_; }
    void SetGridMajor(std::int16_t v) { grid_major_ = v; }

    [[nodiscard]] std::int32_t NumFrozenLayers() const noexcept { return num_frozen_layers_; }
    void SetNumFrozenLayers(std::int32_t v) { num_frozen_layers_ = v; }

    [[nodiscard]] std::int32_t StatusFlag() const noexcept { return status_flag_; }
    void SetStatusFlag(std::int32_t v) { status_flag_ = v; }

    [[nodiscard]] const std::string& StyleSheet() const noexcept { return style_sheet_; }
    void SetStyleSheet(std::string v) { style_sheet_ = std::move(v); }

    [[nodiscard]] std::uint8_t RenderMode() const noexcept { return render_mode_; }
    void SetRenderMode(std::uint8_t v) { render_mode_ = v; }

    [[nodiscard]] bool UcsAtOrigin() const noexcept { return ucs_at_origin_; }
    void SetUcsAtOrigin(bool v) { ucs_at_origin_ = v; }

    [[nodiscard]] bool UcsVp() const noexcept { return ucs_vp_; }
    void SetUcsVp(bool v) { ucs_vp_ = v; }

    [[nodiscard]] Vec3 UcsOrigin() const noexcept { return ucs_origin_; }
    void SetUcsOrigin(const Vec3& v) { ucs_origin_ = v; }

    [[nodiscard]] Vec3 UcsXDir() const noexcept { return ucs_x_dir_; }
    void SetUcsXDir(const Vec3& v) { ucs_x_dir_ = v; }

    [[nodiscard]] Vec3 UcsYDir() const noexcept { return ucs_y_dir_; }
    void SetUcsYDir(const Vec3& v) { ucs_y_dir_ = v; }

    [[nodiscard]] double UcsElevation() const noexcept { return ucs_elevation_; }
    void SetUcsElevation(double v) { ucs_elevation_ = v; }

    [[nodiscard]] std::int16_t UcsOrthoView() const noexcept { return ucs_ortho_view_; }
    void SetUcsOrthoView(std::int16_t v) { ucs_ortho_view_ = v; }

    [[nodiscard]] std::int16_t ShadePlotMode() const noexcept { return shade_plot_mode_; }
    void SetShadePlotMode(std::int16_t v) { shade_plot_mode_ = v; }

    [[nodiscard]] bool HasLighting() const noexcept { return has_lighting_; }
    void SetHasLighting(bool v) { has_lighting_ = v; }
    [[nodiscard]] bool UseDefaultLights() const noexcept { return use_default_lights_; }
    void SetUseDefaultLights(bool v) { use_default_lights_ = v; }

    [[nodiscard]] std::int16_t DefaultLightingType() const noexcept { return default_lighting_type_; }
    void SetDefaultLightingType(std::int16_t v) { default_lighting_type_ = v; }
    [[nodiscard]] double Brightness() const noexcept { return brightness_; }
    void SetBrightness(double v) { brightness_ = v; }
    [[nodiscard]] double Contrast() const noexcept { return contrast_; }
    void SetContrast(double v) { contrast_ = v; }

    [[nodiscard]] std::int16_t AmbientColorIndex() const noexcept { return ambient_color_index_; }
    void SetAmbientColorIndex(std::int16_t v) { ambient_color_index_ = v; }

    [[nodiscard]] const std::string& AmbientName() const noexcept { return ambient_name_; }
    void SetAmbientName(const std::string& v) { ambient_name_ = v; }

    [[nodiscard]] const std::string& AmbientBook() const noexcept { return ambient_book_; }
    void SetAmbientBook(const std::string& v) { ambient_book_ = v; }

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
    Vec2 center_{};
    double elevation_ = 0.0;
    double width_ = 0.0;
    double height_ = 0.0;
    Vec2 view_target_{};
    double view_target_z_ = 0.0;
    Vec2 view_direction_{};
    double view_direction_z_ = 0.0;
    double twist_ = 0.0;
    double view_size_ = 0.0;
    double lens_length_ = 0.0;
    double front_clip_z_ = 0.0;
    double back_clip_z_ = 0.0;
    double snap_angle_ = 0.0;
    Vec2 view_center_{};
    Vec2 snap_base_{};
    Vec2 snap_unit_{};
    Vec2 grid_unit_{};
    std::int16_t circle_zoom_ = 0;
    std::int16_t grid_major_ = -1;
    std::int32_t num_frozen_layers_ = 0;
    std::int32_t status_flag_ = 0;
    std::string style_sheet_;
    std::uint8_t render_mode_ = 0;
    bool ucs_at_origin_ = false;
    bool ucs_vp_ = false;
    Vec3 ucs_origin_{};
    Vec3 ucs_x_dir_{1.0, 0.0, 0.0};
    Vec3 ucs_y_dir_{0.0, 1.0, 0.0};
    double ucs_elevation_ = 0.0;
    std::int16_t ucs_ortho_view_ = 0;
    std::int16_t shade_plot_mode_ = -1;
    bool has_lighting_ = false;
    bool use_default_lights_ = false;
    std::int16_t default_lighting_type_ = 0;
    double brightness_ = 0.0;
    double contrast_ = 0.0;
    std::int16_t ambient_color_index_ = 0;
    std::string ambient_name_;
    std::string ambient_book_;
};

}
