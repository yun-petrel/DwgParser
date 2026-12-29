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
#include <cstdint>
#include <string>
#include <vector>

#include "dwg/core/model/entity.hpp"

namespace dwg::core {

class MLeaderStyleObject final : public Entity {
public:
    explicit MLeaderStyleObject(std::uint64_t handle = 0) noexcept
        : Entity(handle, EntityType::kMLeaderStyle) {}

    [[nodiscard]] Box3 Bounds() const override { return Box3{}; }
    [[nodiscard]] bool HitTest(const Vec3& , double ) const override {
        return false;
    }
    EditStatus Translate(const Vec3& ) override {
        return EditStatus::Fail("MLeaderStyleObject 是对象侧记录，无几何可平移");
    }

    [[nodiscard]] const std::string& Description() const noexcept { return description_; }
    void SetDescription(std::string v) { description_ = std::move(v); }
    [[nodiscard]] const std::string& TextDefault() const noexcept { return text_default_; }
    void SetTextDefault(std::string v) { text_default_ = std::move(v); }

    [[nodiscard]] std::uint32_t ContentType() const noexcept { return content_type_; }
    void SetContentType(std::uint32_t v) noexcept { content_type_ = v; }

    [[nodiscard]] std::uint32_t LeaderType() const noexcept { return leader_type_; }
    void SetLeaderType(std::uint32_t v) noexcept { leader_type_ = v; }
    [[nodiscard]] std::uint32_t MaxPoints() const noexcept { return max_points_; }
    void SetMaxPoints(std::uint32_t v) noexcept { max_points_ = v; }
    [[nodiscard]] std::uint32_t TextAngleType() const noexcept { return text_angle_type_; }
    void SetTextAngleType(std::uint32_t v) noexcept { text_angle_type_ = v; }
    [[nodiscard]] std::uint32_t TextAlignType() const noexcept { return text_align_type_; }
    void SetTextAlignType(std::uint32_t v) noexcept { text_align_type_ = v; }

    [[nodiscard]] double ArrowHeadSize() const noexcept { return arrow_head_size_; }
    void SetArrowHeadSize(double v) noexcept { arrow_head_size_ = v; }
    [[nodiscard]] double TextHeight() const noexcept { return text_height_; }
    void SetTextHeight(double v) noexcept { text_height_ = v; }
    [[nodiscard]] double Scale() const noexcept { return scale_; }
    void SetScale(double v) noexcept { scale_ = v; }
    [[nodiscard]] double BreakSize() const noexcept { return break_size_; }
    void SetBreakSize(double v) noexcept { break_size_ = v; }

    [[nodiscard]] std::uint32_t LineColor() const noexcept { return line_color_; }
    void SetLineColor(std::uint32_t v) noexcept { line_color_ = v; }
    [[nodiscard]] std::uint32_t TextColor() const noexcept { return text_color_; }
    void SetTextColor(std::uint32_t v) noexcept { text_color_ = v; }
    [[nodiscard]] std::uint32_t BlockColor() const noexcept { return block_color_; }
    void SetBlockColor(std::uint32_t v) noexcept { block_color_ = v; }

    [[nodiscard]] std::uint32_t MLeaderOrder() const noexcept { return mleader_order_; }
    void SetMLeaderOrder(std::uint32_t v) noexcept { mleader_order_ = v; }
    [[nodiscard]] std::uint32_t LeaderOrder() const noexcept { return leader_order_; }
    void SetLeaderOrder(std::uint32_t v) noexcept { leader_order_ = v; }

    [[nodiscard]] double FirstSegAngle() const noexcept { return first_seg_angle_; }
    void SetFirstSegAngle(double v) noexcept { first_seg_angle_ = v; }
    [[nodiscard]] double SecondSegAngle() const noexcept { return second_seg_angle_; }
    void SetSecondSegAngle(double v) noexcept { second_seg_angle_ = v; }

    [[nodiscard]] std::int32_t Lineweight() const noexcept { return lineweight_; }
    void SetLineweight(std::int32_t v) noexcept { lineweight_ = v; }

    [[nodiscard]] bool HasLanding() const noexcept { return has_landing_; }
    void SetHasLanding(bool v) noexcept { has_landing_ = v; }
    [[nodiscard]] double LandingGap() const noexcept { return landing_gap_; }
    void SetLandingGap(double v) noexcept { landing_gap_ = v; }
    [[nodiscard]] bool HasDogleg() const noexcept { return has_dogleg_; }
    void SetHasDogleg(bool v) noexcept { has_dogleg_ = v; }
    [[nodiscard]] double LandingDist() const noexcept { return landing_dist_; }
    void SetLandingDist(double v) noexcept { landing_dist_ = v; }

    [[nodiscard]] std::uint32_t AttachLeft() const noexcept { return attach_left_; }
    void SetAttachLeft(std::uint32_t v) noexcept { attach_left_ = v; }
    [[nodiscard]] std::uint32_t AttachRight() const noexcept { return attach_right_; }
    void SetAttachRight(std::uint32_t v) noexcept { attach_right_ = v; }
    [[nodiscard]] std::uint32_t BlockConnection() const noexcept { return block_connection_; }
    void SetBlockConnection(std::uint32_t v) noexcept { block_connection_ = v; }

    [[nodiscard]] bool HasTextFrame() const noexcept { return has_text_frame_; }
    void SetHasTextFrame(bool v) noexcept { has_text_frame_ = v; }
    [[nodiscard]] bool TextAlwaysLeft() const noexcept { return text_always_left_; }
    void SetTextAlwaysLeft(bool v) noexcept { text_always_left_ = v; }

    [[nodiscard]] double AlignSpace() const noexcept { return align_space_; }
    void SetAlignSpace(double v) noexcept { align_space_ = v; }

    [[nodiscard]] double BlockScaleX() const noexcept { return block_scale_x_; }
    void SetBlockScaleX(double v) noexcept { block_scale_x_ = v; }
    [[nodiscard]] double BlockScaleY() const noexcept { return block_scale_y_; }
    void SetBlockScaleY(double v) noexcept { block_scale_y_ = v; }
    [[nodiscard]] double BlockScaleZ() const noexcept { return block_scale_z_; }
    void SetBlockScaleZ(double v) noexcept { block_scale_z_ = v; }
    [[nodiscard]] bool UseBlockScale() const noexcept { return use_block_scale_; }
    void SetUseBlockScale(bool v) noexcept { use_block_scale_ = v; }

    [[nodiscard]] double BlockRotation() const noexcept { return block_rotation_; }
    void SetBlockRotation(double v) noexcept { block_rotation_ = v; }
    [[nodiscard]] bool UseBlockRotation() const noexcept { return use_block_rotation_; }
    void SetUseBlockRotation(bool v) noexcept { use_block_rotation_ = v; }

    [[nodiscard]] bool IsChanged() const noexcept { return is_changed_; }
    void SetIsChanged(bool v) noexcept { is_changed_ = v; }
    [[nodiscard]] bool IsAnnotative() const noexcept { return is_annotative_; }
    void SetIsAnnotative(bool v) noexcept { is_annotative_ = v; }

    [[nodiscard]] std::uint32_t ClassVersion() const noexcept { return class_version_; }
    void SetClassVersion(std::uint32_t v) noexcept { class_version_ = v; }
    [[nodiscard]] std::uint32_t AttachDir() const noexcept { return attach_dir_; }
    void SetAttachDir(std::uint32_t v) noexcept { attach_dir_ = v; }
    [[nodiscard]] std::uint32_t AttachTop() const noexcept { return attach_top_; }
    void SetAttachTop(std::uint32_t v) noexcept { attach_top_ = v; }
    [[nodiscard]] std::uint32_t AttachBottom() const noexcept { return attach_bottom_; }
    void SetAttachBottom(std::uint32_t v) noexcept { attach_bottom_ = v; }

    [[nodiscard]] bool TextExtended() const noexcept { return text_extended_; }
    void SetTextExtended(bool v) noexcept { text_extended_ = v; }

    [[nodiscard]] std::uint64_t OwnerHandle() const noexcept { return owner_handle_; }
    [[nodiscard]] const std::vector<std::uint64_t>& ReactorHandles() const noexcept {
        return reactor_handles_;
    }
    [[nodiscard]] std::uint64_t XdicHandle() const noexcept { return xdic_handle_; }

    [[nodiscard]] const std::vector<std::uint64_t>& StyleRefs() const noexcept {
        return style_refs_;
    }

    [[nodiscard]] std::uint64_t StyleRef(std::size_t index) const noexcept {
        return index < style_refs_.size() ? style_refs_[index] : 0;
    }
    [[nodiscard]] std::uint64_t LineTypeHandle() const noexcept { return StyleRef(0); }
    [[nodiscard]] std::uint64_t ArrowHeadHandle() const noexcept { return StyleRef(1); }
    [[nodiscard]] std::uint64_t TextStyleHandle() const noexcept { return StyleRef(2); }
    [[nodiscard]] std::uint64_t BlockHandle() const noexcept { return StyleRef(3); }

    [[nodiscard]] bool TailCaptured() const noexcept { return tail_captured_; }
    void SetTail(std::uint64_t owner, std::vector<std::uint64_t> reactors, std::uint64_t xdic,
                 std::vector<std::uint64_t> refs) {
        owner_handle_ = owner;
        reactor_handles_ = std::move(reactors);
        xdic_handle_ = xdic;
        style_refs_ = std::move(refs);
        tail_captured_ = true;
    }

    [[nodiscard]] bool Closed() const noexcept { return closed_; }
    void SetClosed(bool v) noexcept { closed_ = v; }

private:
    std::string description_;
    std::string text_default_;
    std::uint32_t content_type_ = 0;
    std::uint32_t leader_type_ = 0;
    std::uint32_t max_points_ = 0;
    std::uint32_t text_angle_type_ = 0;
    std::uint32_t text_align_type_ = 0;
    std::uint32_t line_color_ = 0;
    std::uint32_t text_color_ = 0;
    std::uint32_t block_color_ = 0;
    double arrow_head_size_ = 0.0;
    double text_height_ = 0.0;
    double scale_ = 1.0;
    double break_size_ = 0.0;
    std::uint32_t mleader_order_ = 0;
    std::uint32_t leader_order_ = 0;
    double first_seg_angle_ = 0.0;
    double second_seg_angle_ = 0.0;
    std::int32_t lineweight_ = -1;
    bool has_landing_ = false;
    double landing_gap_ = 0.0;
    bool has_dogleg_ = false;
    double landing_dist_ = 0.0;
    std::uint32_t attach_left_ = 0;
    std::uint32_t attach_right_ = 0;
    std::uint32_t block_connection_ = 0;
    bool has_text_frame_ = false;
    bool text_always_left_ = false;
    double align_space_ = 0.0;
    double block_scale_x_ = 0.0;
    double block_scale_y_ = 0.0;
    double block_scale_z_ = 0.0;
    bool use_block_scale_ = false;
    double block_rotation_ = 0.0;
    bool use_block_rotation_ = false;
    bool is_changed_ = false;
    bool is_annotative_ = false;
    std::uint32_t class_version_ = 0;
    std::uint32_t attach_dir_ = 0;
    std::uint32_t attach_top_ = 0;
    std::uint32_t attach_bottom_ = 0;
    bool text_extended_ = false;
    std::uint64_t owner_handle_ = 0;
    std::vector<std::uint64_t> reactor_handles_;
    std::uint64_t xdic_handle_ = 0;
    std::vector<std::uint64_t> style_refs_;
    bool tail_captured_ = false;
    bool closed_ = false;
};

class MaterialObject final : public Entity {
public:

    struct Map {
        double blend_factor = 0.0;
        std::uint8_t source = 0;
        std::string filename;

        std::array<double, 16> transmatrix{};
    };

    explicit MaterialObject(std::uint64_t handle = 0) noexcept
        : Entity(handle, EntityType::kMaterial) {}

    [[nodiscard]] Box3 Bounds() const override { return Box3{}; }
    [[nodiscard]] bool HitTest(const Vec3& , double ) const override {
        return false;
    }
    EditStatus Translate(const Vec3& ) override {
        return EditStatus::Fail("MaterialObject 是对象侧记录，无几何可平移");
    }

    [[nodiscard]] const std::string& Name() const noexcept { return name_; }
    void SetName(std::string v) { name_ = std::move(v); }
    [[nodiscard]] const std::string& Description() const noexcept { return description_; }
    void SetDescription(std::string v) { description_ = std::move(v); }

    void SetAmbient(std::uint32_t rgb, double factor) noexcept {
        ambient_rgb_ = rgb;
        ambient_factor_ = factor;
    }
    [[nodiscard]] std::uint32_t AmbientRgb() const noexcept { return ambient_rgb_; }
    [[nodiscard]] double AmbientFactor() const noexcept { return ambient_factor_; }
    void SetDiffuse(std::uint32_t rgb, double factor) noexcept {
        diffuse_rgb_ = rgb;
        diffuse_factor_ = factor;
    }
    [[nodiscard]] std::uint32_t DiffuseRgb() const noexcept { return diffuse_rgb_; }
    [[nodiscard]] double DiffuseFactor() const noexcept { return diffuse_factor_; }
    void SetSpecular(std::uint32_t rgb, double factor) noexcept {
        specular_rgb_ = rgb;
        specular_factor_ = factor;
    }
    [[nodiscard]] std::uint32_t SpecularRgb() const noexcept { return specular_rgb_; }
    [[nodiscard]] double SpecularFactor() const noexcept { return specular_factor_; }
    [[nodiscard]] const Map& MapAt(std::size_t i) const noexcept { return maps_[i]; }
    void SetMap(std::size_t i, Map m) { maps_[i] = std::move(m); }
    [[nodiscard]] double SpecularGlossFactor() const noexcept { return specular_gloss_factor_; }
    void SetSpecularGlossFactor(double v) noexcept { specular_gloss_factor_ = v; }
    [[nodiscard]] double OpacityPercent() const noexcept { return opacity_percent_; }
    void SetOpacityPercent(double v) noexcept { opacity_percent_ = v; }
    [[nodiscard]] double RefractionIndex() const noexcept { return refraction_index_; }
    void SetRefractionIndex(double v) noexcept { refraction_index_ = v; }

    [[nodiscard]] double Translucence() const noexcept { return translucence_; }
    void SetTranslucence(double v) noexcept { translucence_ = v; }
    [[nodiscard]] double SelfIllumination() const noexcept { return self_illumination_; }
    void SetSelfIllumination(double v) noexcept { self_illumination_ = v; }
    [[nodiscard]] double Reflectivity() const noexcept { return reflectivity_; }
    void SetReflectivity(double v) noexcept { reflectivity_ = v; }
    [[nodiscard]] std::uint32_t IlluminationModel() const noexcept { return illumination_model_; }
    void SetIlluminationModel(std::uint32_t v) noexcept { illumination_model_ = v; }
    [[nodiscard]] std::uint32_t ChannelFlags() const noexcept { return channel_flags_; }
    void SetChannelFlags(std::uint32_t v) noexcept { channel_flags_ = v; }
    [[nodiscard]] std::uint32_t Mode() const noexcept { return mode_; }
    void SetMode(std::uint32_t v) noexcept { mode_ = v; }

    [[nodiscard]] bool Closed() const noexcept { return closed_; }
    void SetClosed(bool v) noexcept { closed_ = v; }

private:
    std::string name_;
    std::string description_;
    std::uint32_t ambient_rgb_ = 0;
    double ambient_factor_ = 1.0;
    std::uint32_t diffuse_rgb_ = 0;
    double diffuse_factor_ = 1.0;
    std::uint32_t specular_rgb_ = 0;
    double specular_factor_ = 1.0;
    std::array<Map, 6> maps_{};
    double specular_gloss_factor_ = 0.0;
    double opacity_percent_ = 0.0;
    double refraction_index_ = 0.0;
    double translucence_ = 0.0;
    double self_illumination_ = 0.0;
    double reflectivity_ = 0.0;
    std::uint32_t illumination_model_ = 0;
    std::uint32_t channel_flags_ = 0;
    std::uint32_t mode_ = 0;
    bool closed_ = false;
};

class CellStyleMapObject final : public Entity {
public:

    struct CmcTriple {
        std::int32_t index = 0;
        std::uint32_t rgb = 0;
        std::uint8_t flag = 0;
    };

    struct ContentFormat {
        std::uint32_t property_override_flags = 0;
        std::uint32_t property_flags = 0;
        std::uint32_t value_data_type = 0;
        std::uint32_t value_unit_type = 0;
        std::string value_format_string;
        double rotation = 0.0;
        double block_scale = 0.0;
        std::uint32_t cell_alignment = 0;
        CmcTriple content_color;
        double text_height = 0.0;
    };

    struct Border {
        std::uint32_t index_mask = 0;
        std::uint32_t border_overrides = 0;
        std::uint32_t border_type = 0;
        CmcTriple color;
        std::uint32_t lineweight = 0;
        std::uint32_t visible = 0;
        double double_line_spacing = 0.0;
    };

    struct Cell {
        std::uint32_t cell_type = 0;
        std::uint32_t data_flags = 0;
        std::uint32_t id = 0;
        std::uint32_t entry_type = 0;
        std::uint32_t num_borders = 0;
        std::string name;

        std::uint64_t text_style = 0;

        std::vector<std::uint64_t> border_ltypes;

        bool has_style_body = false;
        std::uint32_t property_override_flags = 0;
        std::uint32_t merge_flags = 0;
        CmcTriple bg_color;
        std::uint32_t content_layout = 0;
        ContentFormat content_format;
        std::uint32_t margin_override_flags = 0;
        std::array<double, 6> margins{};
        std::vector<Border> borders;
    };

    explicit CellStyleMapObject(std::uint64_t handle = 0) noexcept
        : Entity(handle, EntityType::kCellStyleMap) {}

    [[nodiscard]] Box3 Bounds() const override { return Box3{}; }
    [[nodiscard]] bool HitTest(const Vec3& , double ) const override {
        return false;
    }
    EditStatus Translate(const Vec3& ) override {
        return EditStatus::Fail("CellStyleMapObject 是对象侧记录，无几何可平移");
    }

    [[nodiscard]] std::int32_t NumCells() const noexcept { return num_cells_; }
    void SetNumCells(std::int32_t v) noexcept { num_cells_ = v; }
    [[nodiscard]] const std::vector<Cell>& Cells() const noexcept { return cells_; }
    void AddCell(Cell c) { cells_.push_back(std::move(c)); }

    Cell& CellAt(std::size_t i) { return cells_[i]; }

    [[nodiscard]] std::uint64_t OwnerHandle() const noexcept { return owner_handle_; }
    [[nodiscard]] const std::vector<std::uint64_t>& ReactorHandles() const noexcept {
        return reactor_handles_;
    }
    [[nodiscard]] std::uint64_t XdicHandle() const noexcept { return xdic_handle_; }

    [[nodiscard]] bool TailCaptured() const noexcept { return tail_captured_; }
    void SetTail(std::uint64_t owner, std::vector<std::uint64_t> reactors, std::uint64_t xdic) {
        owner_handle_ = owner;
        reactor_handles_ = std::move(reactors);
        xdic_handle_ = xdic;
        tail_captured_ = true;
    }

    [[nodiscard]] bool Closed() const noexcept { return closed_; }
    void SetClosed(bool v) noexcept { closed_ = v; }

private:
    std::int32_t num_cells_ = 0;
    std::vector<Cell> cells_;
    std::uint64_t owner_handle_ = 0;
    std::vector<std::uint64_t> reactor_handles_;
    std::uint64_t xdic_handle_ = 0;
    bool tail_captured_ = false;
    bool closed_ = false;
};

}
