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
#include <utility>
#include <vector>

#include "dwg/core/model/entity.hpp"
#include "dwg/core/model/entity_visitor.hpp"

namespace dwg::core {

enum class DimSubtype : std::uint8_t {
    kLinear = 0,
    kAligned,
    kRadius,
    kDiameter,
    kAng3pt,
    kAng2ln,
    kOrdinate,
};

[[nodiscard]] std::string_view DimSubtypeName(DimSubtype s) noexcept;

class DimensionBase : public Entity {
public:

    [[nodiscard]] GeometryKind GeometryKindOf() const noexcept override {
        return GeometryKind::kTable;
    }

    DimensionBase(EntityHandle handle, EntityType type) noexcept : Entity(handle, type) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    void Accept(MutableEntityVisitor& visitor) override { visitor.Visit(*this); }

    [[nodiscard]] DimSubtype Subtype() const noexcept { return subtype_; }
    void SetSubtype(DimSubtype s) noexcept { subtype_ = s; }

    [[nodiscard]] Vec2 TextMid() const noexcept { return text_mid; }
    void SetTextMid(const Vec2& p) {
        text_mid = p;
        MarkModelEdited();
    }

    [[nodiscard]] double Measurement() const noexcept { return measurement_; }
    void SetMeasurement(double v) {
        measurement_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] const std::string& UserText() const noexcept { return user_text_; }
    void SetUserText(std::string v) {
        user_text_ = std::move(v);
        MarkModelEdited();
    }

    [[nodiscard]] double TextRotation() const noexcept { return text_rotation_; }
    void SetTextRotation(double v) {
        text_rotation_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] std::uint8_t TextFlags() const noexcept { return text_flags_; }
    void SetTextFlags(std::uint8_t v) noexcept { text_flags_ = v; }

    [[nodiscard]] std::int16_t Attachment() const noexcept { return attachment_; }
    void SetAttachment(std::int16_t v) noexcept { attachment_ = v; }

    [[nodiscard]] double Elevation() const noexcept { return elevation_; }
    void SetElevation(double v) noexcept { elevation_ = v; }

    [[nodiscard]] Vec3 Extrusion() const noexcept { return extrusion_; }
    void SetExtrusion(const Vec3& v) noexcept { extrusion_ = v; }

    [[nodiscard]] const std::vector<Vec3>& Points() const noexcept { return points_; }
    void AddPoint(const Vec3& p) { points_.push_back(p); }
    void ClearPoints() { points_.clear(); }

    [[nodiscard]] EntityHandle StyleHandle() const noexcept { return style_handle_; }
    void SetStyleHandle(EntityHandle h) noexcept { style_handle_ = h; }

    [[nodiscard]] const std::vector<std::pair<std::int16_t, double>>& DimStyleOverrides()
        const noexcept {
        return dim_style_overrides_;
    }
    void SetDimStyleOverrides(std::vector<std::pair<std::int16_t, double>> v) {
        dim_style_overrides_ = std::move(v);
        MarkModelEdited();
    }

    [[nodiscard]] const std::vector<std::pair<std::int16_t, EntityHandle>>&
    DimStyleHandleOverrides() const noexcept {
        return dim_style_handle_overrides_;
    }
    void SetDimStyleHandleOverrides(std::vector<std::pair<std::int16_t, EntityHandle>> v) {
        dim_style_handle_overrides_ = std::move(v);
        MarkModelEdited();
    }

    [[nodiscard]] virtual double DimLineRotation() const noexcept { return 0.0; }

    [[nodiscard]] EntityHandle DimBlockHandle() const noexcept { return dim_block_handle_; }
    void SetDimBlockHandle(EntityHandle h) noexcept { dim_block_handle_ = h; }

    [[nodiscard]] std::int16_t LspaceStyle() const noexcept { return lspace_style_; }
    void SetLspaceStyle(std::int16_t v) noexcept { lspace_style_ = v; }

    [[nodiscard]] double LspaceFactor() const noexcept { return lspace_factor_; }
    void SetLspaceFactor(double v) noexcept { lspace_factor_ = v; }

    [[nodiscard]] Vec3 InsScale() const noexcept { return ins_scale_; }
    void SetInsScale(const Vec3& v) noexcept { ins_scale_ = v; }

    [[nodiscard]] Vec2 CloneInsPt() const noexcept { return clone_ins_pt_; }
    void SetCloneInsPt(const Vec2& p) noexcept { clone_ins_pt_ = p; }

    [[nodiscard]] Box3 Bounds() const override;
    [[nodiscard]] bool HitTest(const Vec3& point, double tolerance) const override;
    [[nodiscard]] std::vector<Grip> Grips() const override;
    EditStatus MoveGrip(std::uint32_t index, const Vec3& to) override;
    EditStatus Translate(const Vec3& delta) override;
    EditStatus Transform(const Matrix2d& m) override;
    [[nodiscard]] std::vector<edit::PropertyRow> CustomProperties() const override;
    EditStatus Apply(const edit::EditCommand& command) override;
    [[nodiscard]] std::string Describe() const override;

protected:

    [[nodiscard]] Box3 GeometryBounds() const;

    [[nodiscard]] bool LinearDimFrame(Vec3& dim_start, Vec3& dir) const;

private:
    DimSubtype subtype_ = DimSubtype::kLinear;
    Vec2 text_mid{};
    double measurement_ = 0.0;
    std::string user_text_;
    double text_rotation_ = 0.0;
    std::uint8_t text_flags_ = 0;
    std::int16_t attachment_ = 0;
    double elevation_ = 0.0;
    Vec3 extrusion_{0.0, 0.0, 1.0};
    std::vector<Vec3> points_;
    EntityHandle style_handle_ = 0;
    EntityHandle dim_block_handle_ = 0;
    std::vector<std::pair<std::int16_t, double>> dim_style_overrides_;
    std::vector<std::pair<std::int16_t, EntityHandle>> dim_style_handle_overrides_;
    std::int16_t lspace_style_ = 0;
    double lspace_factor_ = 0.0;
    Vec3 ins_scale_{0.0, 0.0, 0.0};
    Vec2 clone_ins_pt_{};
};

class DimensionLinear final : public DimensionBase {
public:
    explicit DimensionLinear(EntityHandle handle = 0) noexcept
        : DimensionBase(handle, EntityType::kDimension) {
        SetSubtype(DimSubtype::kLinear);
    }
    [[nodiscard]] double ObliqueAngle() const noexcept { return oblique_; }
    void SetObliqueAngle(double v) noexcept { oblique_ = v; }
    [[nodiscard]] double DimRotation() const noexcept { return dim_rotation_; }
    void SetDimRotation(double v) noexcept { dim_rotation_ = v; }
    [[nodiscard]] double DimLineRotation() const noexcept override { return dim_rotation_; }

private:
    double oblique_ = 0.0;
    double dim_rotation_ = 0.0;
};

class DimensionAligned final : public DimensionBase {
public:
    explicit DimensionAligned(EntityHandle handle = 0) noexcept
        : DimensionBase(handle, EntityType::kDimension) {
        SetSubtype(DimSubtype::kAligned);
    }
    [[nodiscard]] double ObliqueAngle() const noexcept { return oblique_; }
    void SetObliqueAngle(double v) noexcept { oblique_ = v; }

private:
    double oblique_ = 0.0;
};

class DimensionRadius final : public DimensionBase {
public:
    explicit DimensionRadius(EntityHandle handle = 0) noexcept
        : DimensionBase(handle, EntityType::kDimension) {
        SetSubtype(DimSubtype::kRadius);
    }
    [[nodiscard]] double LeaderLength() const noexcept { return leader_len_; }
    void SetLeaderLength(double v) noexcept { leader_len_ = v; }

private:
    double leader_len_ = 0.0;
};

class DimensionDiameter final : public DimensionBase {
public:
    explicit DimensionDiameter(EntityHandle handle = 0) noexcept
        : DimensionBase(handle, EntityType::kDimension) {
        SetSubtype(DimSubtype::kDiameter);
    }
    [[nodiscard]] double LeaderLength() const noexcept { return leader_len_; }
    void SetLeaderLength(double v) noexcept { leader_len_ = v; }

private:
    double leader_len_ = 0.0;
};

class DimensionAng3pt final : public DimensionBase {
public:
    explicit DimensionAng3pt(EntityHandle handle = 0) noexcept
        : DimensionBase(handle, EntityType::kDimension) {
        SetSubtype(DimSubtype::kAng3pt);
    }
};

class DimensionAng2ln final : public DimensionBase {
public:
    explicit DimensionAng2ln(EntityHandle handle = 0) noexcept
        : DimensionBase(handle, EntityType::kDimension) {
        SetSubtype(DimSubtype::kAng2ln);
    }
};

class DimensionOrdinate final : public DimensionBase {
public:
    explicit DimensionOrdinate(EntityHandle handle = 0) noexcept
        : DimensionBase(handle, EntityType::kDimension) {
        SetSubtype(DimSubtype::kOrdinate);
    }

    [[nodiscard]] std::int16_t OrdinateAxisFlag() const noexcept { return axis_flag_; }
    void SetOrdinateAxisFlag(std::int16_t v) noexcept { axis_flag_ = v; }

private:
    std::int16_t axis_flag_ = 0;
};

}
