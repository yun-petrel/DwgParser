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

class TextBase : public Entity {
public:

    [[nodiscard]] GeometryKind GeometryKindOf() const noexcept override {
        return GeometryKind::kTextual;
    }

    TextBase(EntityHandle handle, EntityType type) noexcept : Entity(handle, type) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    void Accept(MutableEntityVisitor& visitor) override { visitor.Visit(*this); }

    [[nodiscard]] const std::string& Value() const noexcept { return value_; }
    void SetValue(std::string v) {
        value_ = std::move(v);
        MarkModelEdited();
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

    [[nodiscard]] double Height() const noexcept { return height_; }
    void SetHeight(double v) {
        height_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] double Rotation() const noexcept { return rotation_; }
    void SetRotation(double v) {
        rotation_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] double WidthFactor() const noexcept { return width_factor_; }
    void SetWidthFactor(double v) {
        width_factor_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] double ObliqueAngle() const noexcept { return oblique_angle_; }
    void SetObliqueAngle(double v) {
        oblique_angle_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] Vec2 AlignmentPoint() const noexcept { return alignment_point_; }
    void SetAlignmentPoint(const Vec2& p) {
        alignment_point_ = p;
        MarkModelEdited();
    }

    [[nodiscard]] std::int16_t HorizMode() const noexcept { return horiz_mode_; }
    void SetHorizMode(std::int16_t v) {
        horiz_mode_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] std::int16_t VertMode() const noexcept { return vert_mode_; }
    void SetVertMode(std::int16_t v) {
        vert_mode_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] std::int16_t GenerationFlags() const noexcept { return generation_flags_; }
    void SetGenerationFlags(std::int16_t v) {
        generation_flags_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] double Thickness() const noexcept { return thickness_; }
    void SetThickness(double v) {
        thickness_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] double ExtrusionZ() const noexcept { return extrusion_z_; }
    void SetExtrusionZ(double v) {
        extrusion_z_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] std::uint8_t DataFlags() const noexcept { return data_flags_; }
    void SetDataFlags(std::uint8_t v) noexcept { data_flags_ = v; }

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

protected:

    [[nodiscard]] Box3 TextBounds() const;

private:
    std::string value_;
    Vec2 insertion_{};
    double elevation_ = 0.0;
    double height_ = 0.0;
    double rotation_ = 0.0;
    double width_factor_ = 1.0;
    double oblique_angle_ = 0.0;
    Vec2 alignment_point_{};
    std::int16_t horiz_mode_ = 0;
    std::int16_t vert_mode_ = 0;
    std::int16_t generation_flags_ = 0;
    double thickness_ = 0.0;
    double extrusion_z_ = 1.0;
    std::uint8_t data_flags_ = 0xFF;
    EntityHandle style_handle_ = 0;
};

class Text final : public TextBase {
public:
    explicit Text(EntityHandle handle = 0) noexcept : TextBase(handle, EntityType::kText) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using TextBase::Accept;
};

class AttDef final : public TextBase {
public:
    explicit AttDef(EntityHandle handle = 0) noexcept : TextBase(handle, EntityType::kAttDef) {}

    [[nodiscard]] const std::string& Tag() const noexcept { return tag_; }
    void SetTag(std::string v) {
        tag_ = std::move(v);
        MarkModelEdited();
    }

    [[nodiscard]] const std::string& Prompt() const noexcept { return prompt_; }
    void SetPrompt(std::string v) {
        prompt_ = std::move(v);
        MarkModelEdited();
    }

    [[nodiscard]] std::int16_t Flags() const noexcept { return flags_; }
    void SetFlags(std::int16_t v) {
        flags_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] std::int16_t FieldLength() const noexcept { return field_length_; }
    void SetFieldLength(std::int16_t v) {
        field_length_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] std::int16_t LockPosition() const noexcept { return lock_position_; }
    void SetLockPosition(std::int16_t v) {
        lock_position_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] std::int16_t LockedInBlock() const noexcept { return locked_in_block_; }
    void SetLockedInBlock(std::int16_t v) {
        locked_in_block_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] std::int16_t MtextType() const noexcept { return mtext_type_; }
    void SetMtextType(std::int16_t v) {
        mtext_type_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] std::int16_t KeepDuplicate() const noexcept { return keep_duplicate_; }
    void SetKeepDuplicate(std::int16_t v) {
        keep_duplicate_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] std::string Describe() const override;

private:
    std::string tag_;
    std::string prompt_;
    std::int16_t flags_ = 0;
    std::int16_t field_length_ = 0;
    std::int16_t lock_position_ = -1;
    std::int16_t locked_in_block_ = -1;
    std::int16_t mtext_type_ = -1;
    std::int16_t keep_duplicate_ = -1;
};

class Attrib final : public TextBase {
public:
    explicit Attrib(EntityHandle handle = 0) noexcept : TextBase(handle, EntityType::kAttrib) {}

    [[nodiscard]] const std::string& Tag() const noexcept { return tag_; }
    void SetTag(std::string v) {
        tag_ = std::move(v);
        MarkModelEdited();
    }

    [[nodiscard]] std::int16_t Flags() const noexcept { return flags_; }
    void SetFlags(std::int16_t v) {
        flags_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] std::int16_t FieldLength() const noexcept { return field_length_; }
    void SetFieldLength(std::int16_t v) {
        field_length_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] std::int16_t LockPosition() const noexcept { return lock_position_; }
    void SetLockPosition(std::int16_t v) {
        lock_position_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] std::int16_t LockedInBlock() const noexcept { return locked_in_block_; }
    void SetLockedInBlock(std::int16_t v) {
        locked_in_block_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] std::int16_t MtextType() const noexcept { return mtext_type_; }
    void SetMtextType(std::int16_t v) {
        mtext_type_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] std::string Describe() const override;

private:
    std::string tag_;
    std::int16_t flags_ = 0;
    std::int16_t field_length_ = 0;
    std::int16_t lock_position_ = -1;
    std::int16_t locked_in_block_ = -1;
    std::int16_t mtext_type_ = -1;
};

}
