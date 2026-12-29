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
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "dwg/core/model/geometry.hpp"
#include "dwg/core/model/matrix2d.hpp"

#include "dwg/core/edit/edit_types.hpp"

namespace dwg::core {

using EntityHandle = std::uint64_t;

enum class EntityType : std::uint16_t {
    kUnknown = 0,
    kLine,
    kCircle,
    kArc,
    kPoint,
    kEllipse,
    kLwPolyline,
    kPolyline2d,
    kVertex2d,
    kPolyline3d,
    kVertex3d,
    kSpline,
    kShape,
    kText,
    kAttDef,
    kAttrib,
    kMText,
    kInsert,
    kSolid,
    kTrace,
    kFace3d,
    kHatch,
    kDimension,
    kLeader,
    kMLeader,
    kViewport,
    kTable,
    kTableContent,
    kTableGeometry,
    kScale,
    kVisualStyle,
    kSortentsTable,
    kDictionaryVar,
    kDimAssoc,
    kDictionary,
    kPlaceholder,
    kXRecord,
    kDictionaryWdflt,
    kTableStyle,
    kMLeaderStyle,
    kMaterial,
    kCellStyleMap,
    kSectionViewStyle,
    kDetailViewStyle,
    kRegion,
    kSolid3d,
    kBody,
    kWipeout,
    kRay,
    kXLine,
    kMLine,
    kTolerance,
    kBlock,
    kEndBlk,
    kSeqEnd,
    kSymbolTableControl,
    kLayerRecord,
    kBlockHeaderRecord,
    kLtypeRecord,
    kStyleRecord,
    kDimStyleRecord,
    kLayoutRecord,
    kVportRecord,
    kAppidRecord,
    kMLineStyleRecord,
    kMLeaderObjectContextData,
    kMesh,
};

[[nodiscard]] std::string_view EntityTypeName(EntityType type) noexcept;

[[nodiscard]] constexpr bool IsStructuralMarker(EntityType type) noexcept {
    return type == EntityType::kBlock || type == EntityType::kEndBlk ||
           type == EntityType::kSeqEnd;
}

[[nodiscard]] constexpr bool IsCompanionObject(EntityType type) noexcept {
    return type == EntityType::kTableContent || type == EntityType::kTableGeometry ||
           type == EntityType::kScale || type == EntityType::kVisualStyle ||
           type == EntityType::kSortentsTable || type == EntityType::kDictionaryVar ||
           type == EntityType::kDimAssoc ||
           type == EntityType::kDictionary || type == EntityType::kPlaceholder ||
           type == EntityType::kXRecord || type == EntityType::kDictionaryWdflt ||
           type == EntityType::kTableStyle || type == EntityType::kMLeaderStyle ||
           type == EntityType::kMaterial || type == EntityType::kCellStyleMap ||
           type == EntityType::kMLeaderObjectContextData ||
           type == EntityType::kSectionViewStyle || type == EntityType::kDetailViewStyle;
}

[[nodiscard]] constexpr bool IsTableObject(EntityType type) noexcept {
    return type == EntityType::kSymbolTableControl || type == EntityType::kLayerRecord ||
           type == EntityType::kBlockHeaderRecord || type == EntityType::kLtypeRecord ||
           type == EntityType::kStyleRecord || type == EntityType::kDimStyleRecord ||
           type == EntityType::kLayoutRecord || type == EntityType::kVportRecord ||
           type == EntityType::kAppidRecord || type == EntityType::kMLineStyleRecord;
}

[[nodiscard]] constexpr bool IsDrawableEntity(EntityType type) noexcept {
    return !IsStructuralMarker(type) && !IsCompanionObject(type) && !IsTableObject(type);
}

enum class GeometryKind : std::uint8_t {
    kNone = 0,
    kSegment,
    kCircular,
    kPointRun,
    kAngular,
    kArea,
    kTextual,
    kTable,
};

class EntityVisitor;
class MutableEntityVisitor;

class EntityProperties {
public:
    [[nodiscard]] std::uint16_t ColorIndex() const noexcept { return color_index_; }
    void SetColorIndex(std::uint16_t v) noexcept { color_index_ = v; }

    [[nodiscard]] std::uint32_t TrueColor() const noexcept { return true_color_; }
    void SetTrueColor(std::uint32_t v) noexcept { true_color_ = v; }

    [[nodiscard]] bool HasTrueColor() const noexcept { return has_true_color_; }
    void SetHasTrueColor(bool v) noexcept { has_true_color_ = v; }

    [[nodiscard]] std::int16_t LineWeightRaw() const noexcept { return line_weight_raw_; }
    void SetLineWeightRaw(std::int16_t v) noexcept { line_weight_raw_ = v; }

    [[nodiscard]] double LinetypeScale() const noexcept { return linetype_scale_; }
    void SetLinetypeScale(double v) noexcept { linetype_scale_ = v; }

    [[nodiscard]] std::uint8_t LtypeFlags() const noexcept { return ltype_flags_; }
    void SetLtypeFlags(std::uint8_t v) noexcept { ltype_flags_ = v; }

    [[nodiscard]] bool Invisible() const noexcept { return invisible_; }
    void SetInvisible(bool v) noexcept { invisible_ = v; }

    [[nodiscard]] std::uint8_t EntMode() const noexcept { return ent_mode_; }
    void SetEntMode(std::uint8_t v) noexcept { ent_mode_ = v; }

private:
    std::uint16_t color_index_ = 256;
    std::uint32_t true_color_ = 0;
    bool has_true_color_ = false;
    std::int16_t line_weight_raw_ = 0;
    double linetype_scale_ = 1.0;
    std::uint8_t ltype_flags_ = 0;
    bool invisible_ = false;
    std::uint8_t ent_mode_ = 0;
};

struct Grip {

    std::uint32_t index = 0;

    Vec3 position;

    std::string role;
};

struct EditStatus {
    bool ok = true;
    std::string reason;

    static EditStatus Success() { return {}; }
    static EditStatus Fail(std::string why) { return EditStatus{false, std::move(why)}; }
};

struct Hyperlink {
    std::string url;
    std::string description;
};

class Entity {
public:
    Entity(EntityHandle handle, EntityType type) noexcept : handle_(handle), type_(type) {}
    virtual ~Entity() = default;

    Entity(const Entity&) = delete;
    Entity& operator=(const Entity&) = delete;

    [[nodiscard]] EntityHandle HandleId() const noexcept { return handle_; }
    void SetHandle(EntityHandle h) noexcept { handle_ = h; }
    [[nodiscard]] EntityType Type() const noexcept { return type_; }
    [[nodiscard]] std::string_view TypeName() const noexcept { return EntityTypeName(type_); }

    [[nodiscard]] EntityHandle OwnerHandle() const noexcept { return owner_handle_; }
    void SetOwnerHandle(EntityHandle h) noexcept { owner_handle_ = h; }

    [[nodiscard]] EntityHandle LayerHandle() const noexcept { return layer_handle_; }
    void SetLayerHandle(EntityHandle h) noexcept { layer_handle_ = h; }

    [[nodiscard]] EntityHandle LtypeHandle() const noexcept { return ltype_handle_; }
    void SetLtypeHandle(EntityHandle h) noexcept { ltype_handle_ = h; }

    [[nodiscard]] EntityHandle MaterialHandle() const noexcept { return material_handle_; }
    void SetMaterialHandle(EntityHandle h) noexcept { material_handle_ = h; }

    [[nodiscard]] std::uint8_t MaterialFlags() const noexcept { return material_flags_; }
    void SetMaterialFlags(std::uint8_t flags) noexcept { material_flags_ = flags; }

    [[nodiscard]] EntityHandle PlotStyleHandle() const noexcept { return plot_style_handle_; }
    void SetPlotStyleHandle(EntityHandle h) noexcept { plot_style_handle_ = h; }

    [[nodiscard]] EntityHandle VisualStyleHandle() const noexcept { return visual_style_handle_; }
    void SetVisualStyleHandle(EntityHandle h) noexcept { visual_style_handle_ = h; }

    [[nodiscard]] const std::vector<Hyperlink>& Hyperlinks() const noexcept { return hyperlinks_; }
    void SetHyperlinks(std::vector<Hyperlink> links) { hyperlinks_ = std::move(links); }

    [[nodiscard]] EntityProperties& Properties() noexcept { return properties_; }
    [[nodiscard]] const EntityProperties& Properties() const noexcept { return properties_; }

    [[nodiscard]] virtual GeometryKind GeometryKindOf() const noexcept {
        return GeometryKind::kNone;
    }

    virtual void Accept(EntityVisitor& visitor) const;

    virtual void Accept(MutableEntityVisitor& visitor);

    [[nodiscard]] virtual Box3 Bounds() const = 0;

    [[nodiscard]] virtual bool HitTest(const Vec3& point, double tolerance) const = 0;

    [[nodiscard]] virtual std::vector<Grip> Grips() const { return {}; }

    virtual EditStatus MoveGrip(std::uint32_t , const Vec3& ) {
        return EditStatus::Fail("该实体类型不支持拖拽编辑");
    }

    virtual EditStatus Translate(const Vec3& delta) = 0;

    virtual EditStatus Transform(const Matrix2d& ) {
        return EditStatus::Fail("该实体类型不支持二维仿射变换");
    }

    [[nodiscard]] bool ModelEdited() const noexcept { return model_edited_; }
    void MarkModelEdited() noexcept { model_edited_ = true; }
    void ClearModelEdited() noexcept { model_edited_ = false; }

    [[nodiscard]] std::uint16_t SourceVersionCode() const noexcept { return source_version_code_; }
    void SetSourceVersionCode(std::uint16_t code) noexcept { source_version_code_ = code; }

    [[nodiscard]] std::int64_t SourceBodyStartBit() const noexcept { return source_body_start_bit_; }
    void SetSourceBodyStartBit(std::int64_t v) noexcept { source_body_start_bit_ = v; }

    [[nodiscard]] std::int64_t SourceBodyEndBit() const noexcept { return source_body_end_bit_; }
    void SetSourceBodyEndBit(std::int64_t v) noexcept { source_body_end_bit_ = v; }

    [[nodiscard]] virtual std::vector<edit::PropertyRow> CustomProperties() const { return {}; }

    virtual EditStatus Apply(const edit::EditCommand& command);

    [[nodiscard]] static bool IsCommonScalarKey(std::string_view key) noexcept {
        return key == "linetypeScale";
    }

    [[nodiscard]] virtual std::string Describe() const;

protected:

    void InitializeSource(std::uint16_t version_code, std::int64_t body_start_bit,
                          std::int64_t body_end_bit) noexcept {
        source_version_code_ = version_code;
        source_body_start_bit_ = body_start_bit;
        source_body_end_bit_ = body_end_bit;
    }

private:
    EntityHandle handle_ = 0;
    EntityType type_ = EntityType::kUnknown;
    EntityHandle owner_handle_ = 0;
    EntityHandle layer_handle_ = 0;
    EntityHandle ltype_handle_ = 0;
    EntityHandle material_handle_ = 0;
    std::uint8_t material_flags_ = 0;
    EntityHandle plot_style_handle_ = 0;
    EntityHandle visual_style_handle_ = 0;
    std::vector<Hyperlink> hyperlinks_;
    EntityProperties properties_;
    bool model_edited_ = false;
    std::uint16_t source_version_code_ = 0;
    std::int64_t source_body_start_bit_ = 0;
    std::int64_t source_body_end_bit_ = 0;
};

}
