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
#include <vector>

#include "dwg/core/model/entity.hpp"
#include "dwg/core/model/entity_visitor.hpp"

namespace dwg::core {

struct HatchSegment {

    std::uint8_t curve_type = 1;

    Vec2 p1{}, p2{};
    Vec2 center{};

    double radius = 0.0, start_angle = 0.0, end_angle = 0.0;
    Vec2 major_axis{};
    double ratio = 0.0;

    int degree = 0;
    bool rational = false;
    std::vector<double> knots;
    std::vector<Vec2> control_points;
    std::vector<double> weights;

    bool is_polyline = false;
    std::vector<Vec2> polyline_points;
    std::vector<double> bulges;
    bool closed = false;
};

struct HatchPath {
    std::uint32_t flag = 0;
    std::vector<HatchSegment> segments;
    std::uint32_t boundary_handle_count = 0;
};

struct HatchPatternLine {
    double angle = 0.0;
    Vec2 base_point{};
    Vec2 offset{};
    std::vector<double> dashes;
};

struct HatchGradientStop {
    double shift = 0.0;
    std::uint32_t rgb = 0;
    std::int32_t aci_index = 0;
};

class Hatch final : public Entity {
public:
    explicit Hatch(EntityHandle handle = 0) noexcept : Entity(handle, EntityType::kHatch) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] GeometryKind GeometryKindOf() const noexcept override {
        return GeometryKind::kArea;
    }

    [[nodiscard]] bool HasGradientBlock() const noexcept { return has_gradient_block_; }
    void SetHasGradientBlock(bool v) noexcept { has_gradient_block_ = v; }
    [[nodiscard]] bool IsGradientFill() const noexcept { return is_gradient_fill_; }
    void SetIsGradientFill(bool v) { is_gradient_fill_ = v; MarkModelEdited(); }
    [[nodiscard]] double GradientAngle() const noexcept { return gradient_angle_; }
    void SetGradientAngle(double v) { gradient_angle_ = v; MarkModelEdited(); }
    [[nodiscard]] double GradientShift() const noexcept { return gradient_shift_; }
    void SetGradientShift(double v) { gradient_shift_ = v; MarkModelEdited(); }
    [[nodiscard]] bool GradientSingleColor() const noexcept { return gradient_single_color_; }
    void SetGradientSingleColor(bool v) { gradient_single_color_ = v; MarkModelEdited(); }
    [[nodiscard]] double GradientTint() const noexcept { return gradient_tint_; }
    void SetGradientTint(double v) { gradient_tint_ = v; MarkModelEdited(); }
    [[nodiscard]] const std::string& GradientName() const noexcept { return gradient_name_; }
    void SetGradientName(std::string v) { gradient_name_ = std::move(v); MarkModelEdited(); }

    [[nodiscard]] const std::vector<HatchGradientStop>& GradientColors() const noexcept {
        return gradient_colors_;
    }
    std::vector<HatchGradientStop>& MutableGradientColors() { return gradient_colors_; }

    [[nodiscard]] double Elevation() const noexcept { return elevation_; }
    void SetElevation(double v) { elevation_ = v; MarkModelEdited(); }
    [[nodiscard]] Vec3 Extrusion() const noexcept { return extrusion_; }
    void SetExtrusion(const Vec3& v) { extrusion_ = v; MarkModelEdited(); }
    [[nodiscard]] const std::string& PatternName() const noexcept { return pattern_name_; }
    void SetPatternName(std::string v) { pattern_name_ = std::move(v); MarkModelEdited(); }
    [[nodiscard]] bool SolidFill() const noexcept { return solid_fill_; }
    void SetSolidFill(bool v) { solid_fill_ = v; MarkModelEdited(); }
    [[nodiscard]] bool IsAssociative() const noexcept { return is_associative_; }
    void SetIsAssociative(bool v) { is_associative_ = v; MarkModelEdited(); }

    [[nodiscard]] const std::vector<HatchPath>& Paths() const noexcept { return paths_; }
    std::vector<HatchPath>& MutablePaths() { return paths_; }
    [[nodiscard]] std::size_t PathCount() const noexcept { return paths_.size(); }

    [[nodiscard]] std::int16_t Style() const noexcept { return style_; }
    void SetStyle(std::int16_t v) { style_ = v; MarkModelEdited(); }
    [[nodiscard]] std::int16_t PatternType() const noexcept { return pattern_type_; }
    void SetPatternType(std::int16_t v) { pattern_type_ = v; MarkModelEdited(); }
    [[nodiscard]] double PatternAngle() const noexcept { return pattern_angle_; }
    void SetPatternAngle(double v) { pattern_angle_ = v; MarkModelEdited(); }
    [[nodiscard]] double PatternScale() const noexcept { return pattern_scale_; }
    void SetPatternScale(double v) { pattern_scale_ = v; MarkModelEdited(); }
    [[nodiscard]] bool PatternDouble() const noexcept { return pattern_double_; }
    void SetPatternDouble(bool v) { pattern_double_ = v; MarkModelEdited(); }
    [[nodiscard]] const std::vector<HatchPatternLine>& PatternLines() const noexcept {
        return pattern_lines_;
    }
    std::vector<HatchPatternLine>& MutablePatternLines() { return pattern_lines_; }
    [[nodiscard]] bool HasPixelSize() const noexcept { return has_pixel_size_; }
    [[nodiscard]] double PixelSize() const noexcept { return pixel_size_; }
    void SetPixelSize(double v) { pixel_size_ = v; has_pixel_size_ = true; MarkModelEdited(); }
    [[nodiscard]] const std::vector<Vec2>& SeedPoints() const noexcept { return seed_points_; }
    std::vector<Vec2>& MutableSeedPoints() { return seed_points_; }

    [[nodiscard]] bool HasSplineFitpoints() const noexcept { return has_spline_fitpoints_; }
    void SetHasSplineFitpoints(bool v) noexcept { has_spline_fitpoints_ = v; }

    [[nodiscard]] std::vector<Vec2> BoundaryPoints() const;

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
    bool has_gradient_block_ = false;
    bool is_gradient_fill_ = false;
    double gradient_angle_ = 0.0;
    double gradient_shift_ = 0.0;
    bool gradient_single_color_ = false;
    double gradient_tint_ = 0.0;
    std::string gradient_name_;
    std::vector<HatchGradientStop> gradient_colors_;
    double elevation_ = 0.0;
    Vec3 extrusion_{0.0, 0.0, 1.0};
    std::string pattern_name_;
    bool solid_fill_ = false;
    bool is_associative_ = false;
    std::vector<HatchPath> paths_;
    std::int16_t style_ = 0;
    std::int16_t pattern_type_ = 0;
    double pattern_angle_ = 0.0;
    double pattern_scale_ = 0.0;
    bool pattern_double_ = false;
    std::vector<HatchPatternLine> pattern_lines_;
    bool has_pixel_size_ = false;
    double pixel_size_ = 0.0;
    std::vector<Vec2> seed_points_;
    bool has_spline_fitpoints_ = false;
};

}
