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
#include "object_style_records.hpp"

namespace dwg::core {

class ScaleObject final : public Entity {
public:
    explicit ScaleObject(std::uint64_t handle = 0) noexcept
        : Entity(handle, EntityType::kScale) {}

    [[nodiscard]] Box3 Bounds() const override { return Box3{}; }
    [[nodiscard]] bool HitTest(const Vec3& , double ) const override {
        return false;
    }
    EditStatus Translate(const Vec3& ) override {
        return EditStatus::Fail("ScaleObject 是对象侧记录，无几何可平移");
    }

    [[nodiscard]] const std::string& Name() const noexcept { return name_; }
    void SetName(std::string v) { name_ = std::move(v); }
    [[nodiscard]] std::int32_t Flag() const noexcept { return flag_; }
    void SetFlag(std::int32_t v) noexcept { flag_ = v; }
    [[nodiscard]] double PaperUnits() const noexcept { return paper_units_; }
    void SetPaperUnits(double v) noexcept { paper_units_ = v; }
    [[nodiscard]] double DrawingUnits() const noexcept { return drawing_units_; }
    void SetDrawingUnits(double v) noexcept { drawing_units_ = v; }
    [[nodiscard]] bool IsUnitScale() const noexcept { return is_unit_scale_; }
    void SetIsUnitScale(bool v) noexcept { is_unit_scale_ = v; }

    [[nodiscard]] bool Closed() const noexcept { return closed_; }
    void SetClosed(bool v) noexcept { closed_ = v; }

private:
    std::string name_;
    std::int32_t flag_ = 0;
    double paper_units_ = 0.0;
    double drawing_units_ = 0.0;
    bool is_unit_scale_ = false;
    bool closed_ = false;
};

class VisualStyleObject final : public Entity {
public:
    explicit VisualStyleObject(std::uint64_t handle = 0) noexcept
        : Entity(handle, EntityType::kVisualStyle) {}

    [[nodiscard]] Box3 Bounds() const override { return Box3{}; }
    [[nodiscard]] bool HitTest(const Vec3& , double ) const override {
        return false;
    }
    EditStatus Translate(const Vec3& ) override {
        return EditStatus::Fail("VisualStyleObject 是对象侧记录，无几何可平移");
    }

    [[nodiscard]] std::int32_t StyleType() const noexcept { return style_type_; }
    void SetStyleType(std::int32_t v) noexcept { style_type_ = v; }
    [[nodiscard]] const std::string& Description() const noexcept { return description_; }
    void SetDescription(std::string v) { description_ = std::move(v); }
    [[nodiscard]] std::int32_t ExtLightingModel() const noexcept { return ext_lighting_model_; }
    void SetExtLightingModel(std::int32_t v) noexcept { ext_lighting_model_ = v; }
    [[nodiscard]] bool InternalOnly() const noexcept { return internal_only_; }
    void SetInternalOnly(bool v) noexcept { internal_only_ = v; }
    [[nodiscard]] double DisplayBrightness() const noexcept { return display_brightness_; }
    void SetDisplayBrightness(double v) noexcept { display_brightness_ = v; }
    [[nodiscard]] std::int32_t DisplayShadowType() const noexcept { return display_shadow_type_; }
    void SetDisplayShadowType(std::int32_t v) noexcept { display_shadow_type_ = v; }
    [[nodiscard]] std::int32_t EdgeHaloGap() const noexcept { return edge_halo_gap_; }
    void SetEdgeHaloGap(std::int32_t v) noexcept { edge_halo_gap_ = v; }

    [[nodiscard]] bool Closed() const noexcept { return closed_; }
    void SetClosed(bool v) noexcept { closed_ = v; }

    [[nodiscard]] const std::string& BdOutOfSpanField() const noexcept { return bd_out_of_span_field_; }
    void SetBdOutOfSpanField(std::string v) { bd_out_of_span_field_ = std::move(v); }

private:
    std::int32_t style_type_ = 0;
    std::string description_;
    std::int32_t ext_lighting_model_ = 0;
    bool internal_only_ = false;
    double display_brightness_ = 0.0;
    std::int32_t display_shadow_type_ = 0;
    std::int32_t edge_halo_gap_ = 0;
    bool closed_ = false;
    std::string bd_out_of_span_field_;
};

class SortentsTableObject final : public Entity {
public:
    explicit SortentsTableObject(std::uint64_t handle = 0) noexcept
        : Entity(handle, EntityType::kSortentsTable) {}

    [[nodiscard]] Box3 Bounds() const override { return Box3{}; }
    [[nodiscard]] bool HitTest(const Vec3& , double ) const override {
        return false;
    }
    EditStatus Translate(const Vec3& ) override {
        return EditStatus::Fail("SortentsTableObject 是对象侧记录，无几何可平移");
    }

    [[nodiscard]] const std::vector<std::uint64_t>& SortEntityHandles() const noexcept {
        return sort_entity_handles_;
    }
    void SetSortEntityHandles(std::vector<std::uint64_t> v) { sort_entity_handles_ = std::move(v); }

    [[nodiscard]] std::uint64_t BlockOwnerHandle() const noexcept { return block_owner_handle_; }
    void SetBlockOwnerHandle(std::uint64_t v) noexcept { block_owner_handle_ = v; }
    [[nodiscard]] const std::vector<std::uint64_t>& EntityHandles() const noexcept {
        return entity_handles_;
    }
    void SetEntityHandles(std::vector<std::uint64_t> v) { entity_handles_ = std::move(v); }
    [[nodiscard]] bool StringStreamPresent() const noexcept { return string_stream_present_; }
    void SetStringStreamPresent(bool v) noexcept { string_stream_present_ = v; }

    [[nodiscard]] bool EntriesCaptured() const noexcept { return entries_captured_; }
    void SetEntriesCaptured(bool v) noexcept { entries_captured_ = v; }

    [[nodiscard]] bool Closed() const noexcept { return closed_; }
    void SetClosed(bool v) noexcept { closed_ = v; }

private:
    std::vector<std::uint64_t> sort_entity_handles_;
    std::vector<std::uint64_t> entity_handles_;
    std::uint64_t block_owner_handle_ = 0;
    bool string_stream_present_ = false;
    bool entries_captured_ = false;
    bool closed_ = false;
};

class DictionaryVarObject final : public Entity {
public:
    explicit DictionaryVarObject(std::uint64_t handle = 0) noexcept
        : Entity(handle, EntityType::kDictionaryVar) {}

    [[nodiscard]] Box3 Bounds() const override { return Box3{}; }
    [[nodiscard]] bool HitTest(const Vec3& , double ) const override {
        return false;
    }
    EditStatus Translate(const Vec3& ) override {
        return EditStatus::Fail("DictionaryVarObject 是对象侧记录，无几何可平移");
    }

    [[nodiscard]] std::int32_t Schema() const noexcept { return schema_; }
    void SetSchema(std::int32_t v) noexcept { schema_ = v; }
    [[nodiscard]] const std::string& StringValue() const noexcept { return string_value_; }
    void SetStringValue(std::string v) { string_value_ = std::move(v); }

    [[nodiscard]] bool ValueFromStringStream() const noexcept { return value_from_string_stream_; }
    void SetValueFromStringStream(bool v) noexcept { value_from_string_stream_ = v; }

    [[nodiscard]] bool Closed() const noexcept { return closed_; }
    void SetClosed(bool v) noexcept { closed_ = v; }

private:
    std::int32_t schema_ = 0;
    std::string string_value_;
    bool value_from_string_stream_ = false;
    bool closed_ = false;
};

class DictionaryObject final : public Entity {
public:
    explicit DictionaryObject(std::uint64_t handle = 0) noexcept
        : Entity(handle, EntityType::kDictionary) {}

    [[nodiscard]] Box3 Bounds() const override { return Box3{}; }
    [[nodiscard]] bool HitTest(const Vec3& , double ) const override {
        return false;
    }
    EditStatus Translate(const Vec3& ) override {
        return EditStatus::Fail("DictionaryObject 是对象侧记录，无几何可平移");
    }

    [[nodiscard]] std::int32_t NumItems() const noexcept { return num_items_; }
    void SetNumItems(std::int32_t v) noexcept { num_items_ = v; }
    [[nodiscard]] std::int16_t Cloning() const noexcept { return cloning_; }
    void SetCloning(std::int16_t v) noexcept { cloning_ = v; }
    [[nodiscard]] std::uint8_t IsHardOwner() const noexcept { return is_hard_owner_; }
    void SetIsHardOwner(std::uint8_t v) noexcept { is_hard_owner_ = v; }

    [[nodiscard]] const std::vector<std::string>& Keys() const noexcept { return keys_; }
    void SetKeys(std::vector<std::string> v) { keys_ = std::move(v); }
    [[nodiscard]] const std::vector<std::uint64_t>& ItemHandles() const noexcept {
        return item_handles_;
    }
    void SetItemHandles(std::vector<std::uint64_t> v) { item_handles_ = std::move(v); }

    [[nodiscard]] bool EntriesCaptured() const noexcept { return entries_captured_; }
    void SetEntriesCaptured(bool v) noexcept { entries_captured_ = v; }

    [[nodiscard]] bool Closed() const noexcept { return closed_; }
    void SetClosed(bool v) noexcept { closed_ = v; }

private:
    std::int32_t num_items_ = 0;
    std::int16_t cloning_ = 0;
    std::uint8_t is_hard_owner_ = 0;
    std::vector<std::string> keys_;
    std::vector<std::uint64_t> item_handles_;
    bool entries_captured_ = false;
    bool closed_ = false;
};

class PlaceholderObject final : public Entity {
public:
    explicit PlaceholderObject(std::uint64_t handle = 0) noexcept
        : Entity(handle, EntityType::kPlaceholder) {}

    [[nodiscard]] Box3 Bounds() const override { return Box3{}; }
    [[nodiscard]] bool HitTest(const Vec3& , double ) const override {
        return false;
    }
    EditStatus Translate(const Vec3& ) override {
        return EditStatus::Fail("PlaceholderObject 是对象侧记录，无几何可平移");
    }

    [[nodiscard]] bool Closed() const noexcept { return closed_; }
    void SetClosed(bool v) noexcept { closed_ = v; }

private:
    bool closed_ = false;
};

class XRecordObject final : public Entity {
public:

    struct Item {
        enum class Kind { kString, kInteger, kReal, kHandle, kBinary, kPoint };
        std::int32_t code = 0;
        Kind kind = Kind::kInteger;
        std::string text;
        std::int64_t integer = 0;
        double real = 0.0;
        std::vector<std::uint8_t> binary;
        double point[3] = {0.0, 0.0, 0.0};
    };

    explicit XRecordObject(std::uint64_t handle = 0) noexcept
        : Entity(handle, EntityType::kXRecord) {}

    [[nodiscard]] Box3 Bounds() const override { return Box3{}; }
    [[nodiscard]] bool HitTest(const Vec3& , double ) const override {
        return false;
    }
    EditStatus Translate(const Vec3& ) override {
        return EditStatus::Fail("XRecordObject 是对象侧记录，无几何可平移");
    }

    [[nodiscard]] std::int32_t XdataSize() const noexcept { return xdata_size_; }
    void SetXdataSize(std::int32_t v) noexcept { xdata_size_ = v; }

    [[nodiscard]] std::int16_t Cloning() const noexcept { return cloning_; }
    void SetCloning(std::int16_t v) noexcept { cloning_ = v; }

    [[nodiscard]] const std::vector<Item>& Items() const noexcept { return items_; }
    std::vector<Item>& MutableItems() noexcept { return items_; }

    [[nodiscard]] bool XdataBeyondDeclared() const noexcept { return xdata_beyond_declared_; }
    void SetXdataBeyondDeclared(bool v) noexcept { xdata_beyond_declared_ = v; }

    [[nodiscard]] bool CloningBeyondFrame() const noexcept { return cloning_beyond_frame_; }
    void SetCloningBeyondFrame(bool v) noexcept { cloning_beyond_frame_ = v; }

    [[nodiscard]] bool Closed() const noexcept { return closed_; }
    void SetClosed(bool v) noexcept { closed_ = v; }

private:
    std::int32_t xdata_size_ = 0;
    std::int16_t cloning_ = 0;
    std::vector<Item> items_;
    bool xdata_beyond_declared_ = false;
    bool cloning_beyond_frame_ = false;
    bool closed_ = false;
};

class DictionaryWdfltObject final : public Entity {
public:
    explicit DictionaryWdfltObject(std::uint64_t handle = 0) noexcept
        : Entity(handle, EntityType::kDictionaryWdflt) {}

    [[nodiscard]] Box3 Bounds() const override { return Box3{}; }
    [[nodiscard]] bool HitTest(const Vec3& , double ) const override {
        return false;
    }
    EditStatus Translate(const Vec3& ) override {
        return EditStatus::Fail("DictionaryWdfltObject 是对象侧记录，无几何可平移");
    }

    [[nodiscard]] std::int32_t NumEntries() const noexcept { return num_entries_; }
    void SetNumEntries(std::int32_t v) noexcept { num_entries_ = v; }
    [[nodiscard]] std::int16_t DupCloning() const noexcept { return dup_cloning_; }
    void SetDupCloning(std::int16_t v) noexcept { dup_cloning_ = v; }
    [[nodiscard]] std::uint8_t HardOwner() const noexcept { return hard_owner_; }
    void SetHardOwner(std::uint8_t v) noexcept { hard_owner_ = v; }

    [[nodiscard]] const std::vector<std::string>& EntryNames() const noexcept {
        return entry_names_;
    }
    void SetEntryNames(std::vector<std::string> v) { entry_names_ = std::move(v); }

    [[nodiscard]] const std::string& DefaultEntryName() const noexcept {
        return default_entry_name_;
    }
    void SetDefaultEntryName(std::string v) { default_entry_name_ = std::move(v); }

    [[nodiscard]] const std::vector<std::uint64_t>& ItemHandles() const noexcept {
        return item_handles_;
    }
    void SetItemHandles(std::vector<std::uint64_t> v) { item_handles_ = std::move(v); }
    [[nodiscard]] bool EntriesCaptured() const noexcept { return entries_captured_; }
    void SetEntriesCaptured(bool v) noexcept { entries_captured_ = v; }

    [[nodiscard]] bool Closed() const noexcept { return closed_; }
    void SetClosed(bool v) noexcept { closed_ = v; }

private:
    std::int32_t num_entries_ = 0;
    std::int16_t dup_cloning_ = 0;
    std::uint8_t hard_owner_ = 0;
    std::vector<std::string> entry_names_;
    std::string default_entry_name_;
    std::vector<std::uint64_t> item_handles_;
    bool entries_captured_ = false;
    bool closed_ = false;
};

struct TableStyleCmcColor {
    std::int16_t index = 0;
    std::uint32_t rgb = 0;
    std::uint8_t flag = 0;
};

struct TableStyleRow {
    double text_height = 0.0;
    std::int32_t alignment = 0;
    std::int32_t data_type = 0;
    std::int32_t unit_type = 0;
    TableStyleCmcColor text_color{};
    TableStyleCmcColor fill_color{};
    bool has_background = false;
    std::array<std::int32_t, 6> border_line_weights{};
    std::array<TableStyleCmcColor, 6> border_colors{};
    std::array<bool, 6> border_visibilities{};
};

struct TableStyleContentFormat {
    std::int32_t property_override_flags = 0;
    std::int32_t property_flags = 0;
    std::int32_t value_data_type = 0;
    std::int32_t value_unit_type = 0;
    std::string value_format_string;
    double rotation = 0.0;
    double block_scale = 0.0;
    std::int32_t cell_alignment = 0;
    TableStyleCmcColor content_color{};
    double text_height = 0.0;
    std::string value_style;
};

struct TableStyleBorder {
    std::int32_t index_mask = 0;
    std::int32_t border_overrides = 0;
    std::int32_t border_type = 0;
    TableStyleCmcColor color{};
    std::int32_t line_weight = 0;
    std::int32_t border_line_type = 0;
    std::int32_t visible = 0;
    double double_line_spacing = 0.0;
};

struct TableStyleCellStyle {
    std::int32_t type = 0;
    std::int16_t data_flags = 0;
    std::int32_t num_borders = 0;
    std::int32_t property_override_flags = 0;
    std::int32_t merge_flags = 0;
    TableStyleCmcColor background_color{};
    std::int32_t content_layout = 0;
    bool has_content_format = false;
    TableStyleContentFormat content_format{};
    std::int16_t margin_override_flags = 0;
    std::vector<double> margins;
    std::vector<TableStyleBorder> borders;
};

struct TableStyleOverrideCellStyle {
    std::int32_t bl3 = 0;
    TableStyleCellStyle style{};
};

class TableStyleObject final : public Entity {
public:
    explicit TableStyleObject(std::uint64_t handle = 0) noexcept
        : Entity(handle, EntityType::kTableStyle) {}

    [[nodiscard]] Box3 Bounds() const override { return Box3{}; }
    [[nodiscard]] bool HitTest(const Vec3& , double ) const override {
        return false;
    }
    EditStatus Translate(const Vec3& ) override {
        return EditStatus::Fail("TableStyleObject 是对象侧记录，无几何可平移");
    }

    [[nodiscard]] const std::string& Name() const noexcept { return name_; }
    void SetName(std::string v) { name_ = std::move(v); }
    [[nodiscard]] const std::string& Description() const noexcept { return description_; }
    void SetDescription(std::string v) { description_ = std::move(v); }
    [[nodiscard]] std::int32_t Flags() const noexcept { return flags_; }
    void SetFlags(std::int32_t v) noexcept { flags_ = v; }
    [[nodiscard]] std::int32_t FlowDirection() const noexcept { return flow_direction_; }
    void SetFlowDirection(std::int32_t v) noexcept { flow_direction_ = v; }

    [[nodiscard]] double HorizontalCellMargin() const noexcept { return horizontal_cell_margin_; }
    void SetHorizontalCellMargin(double v) noexcept { horizontal_cell_margin_ = v; }
    [[nodiscard]] double VerticalCellMargin() const noexcept { return vertical_cell_margin_; }
    void SetVerticalCellMargin(double v) noexcept { vertical_cell_margin_ = v; }

    [[nodiscard]] int CapturedCellStyles() const noexcept { return captured_cell_styles_; }
    void SetCapturedCellStyles(int v) noexcept { captured_cell_styles_ = v; }

    [[nodiscard]] bool Captured() const noexcept { return captured_; }
    void SetCaptured(bool v) noexcept { captured_ = v; }
    [[nodiscard]] bool ValuesCommitted() const noexcept { return values_committed_; }
    void SetValuesCommitted(bool v) noexcept { values_committed_ = v; }

    [[nodiscard]] bool TitleSuppressed() const noexcept { return title_suppressed_; }
    void SetTitleSuppressed(bool v) noexcept { title_suppressed_ = v; }
    [[nodiscard]] bool HeaderSuppressed() const noexcept { return header_suppressed_; }
    void SetHeaderSuppressed(bool v) noexcept { header_suppressed_ = v; }

    [[nodiscard]] const std::array<TableStyleRow, 3>& Rows() const noexcept { return rows_; }
    void SetRow(std::size_t index, TableStyleRow row) { rows_.at(index) = std::move(row); }

    [[nodiscard]] bool HasBaseCellStyle() const noexcept { return has_base_cell_style_; }
    [[nodiscard]] const TableStyleCellStyle& BaseCellStyle() const noexcept {
        return base_cell_style_;
    }
    void SetBaseCellStyle(TableStyleCellStyle style) {
        base_cell_style_ = std::move(style);
        has_base_cell_style_ = true;
    }

    [[nodiscard]] const std::vector<TableStyleOverrideCellStyle>& OverrideCellStyles()
        const noexcept {
        return override_cell_styles_;
    }
    void AddOverrideCellStyle(std::int32_t bl3, TableStyleCellStyle style) {
        override_cell_styles_.push_back({bl3, std::move(style)});
    }

    [[nodiscard]] bool Closed() const noexcept { return closed_; }
    void SetClosed(bool v) noexcept { closed_ = v; }

private:
    std::string name_;
    std::string description_;
    std::int32_t flags_ = 0;
    std::int32_t flow_direction_ = 0;
    double horizontal_cell_margin_ = 0.0;
    double vertical_cell_margin_ = 0.0;
    int captured_cell_styles_ = 0;
    bool captured_ = false;
    bool values_committed_ = false;
    bool title_suppressed_ = false;
    bool header_suppressed_ = false;
    std::array<TableStyleRow, 3> rows_{};
    bool has_base_cell_style_ = false;
    TableStyleCellStyle base_cell_style_{};
    std::vector<TableStyleOverrideCellStyle> override_cell_styles_;
    bool closed_ = false;
};

struct ViewStyleColor {
    std::int16_t index = 0;
    std::uint32_t rgb = 0;
};

class SectionViewStyleObject final : public Entity {
public:
    explicit SectionViewStyleObject(std::uint64_t handle = 0) noexcept
        : Entity(handle, EntityType::kSectionViewStyle) {}

    [[nodiscard]] Box3 Bounds() const override { return Box3{}; }
    [[nodiscard]] bool HitTest(const Vec3& , double ) const override {
        return false;
    }
    EditStatus Translate(const Vec3& ) override {
        return EditStatus::Fail("SectionViewStyleObject 是对象侧记录，无几何可平移");
    }

    [[nodiscard]] const std::string& Description() const noexcept { return description_; }
    void SetDescription(std::string v) { description_ = std::move(v); }
    [[nodiscard]] const std::string& DisplayName() const noexcept { return display_name_; }
    void SetDisplayName(std::string v) { display_name_ = std::move(v); }

    [[nodiscard]] const std::string& ExcludeCharacters() const noexcept {
        return exclude_characters_;
    }
    void SetExcludeCharacters(std::string v) { exclude_characters_ = std::move(v); }
    [[nodiscard]] const std::string& ViewlabelPattern() const noexcept {
        return viewlabel_pattern_;
    }
    void SetViewlabelPattern(std::string v) { viewlabel_pattern_ = std::move(v); }

    [[nodiscard]] const std::string& HatchPattern() const noexcept { return hatch_pattern_; }
    void SetHatchPattern(std::string v) { hatch_pattern_ = std::move(v); }

    [[nodiscard]] bool IsModified() const noexcept { return is_modified_; }
    void SetIsModified(bool v) noexcept { is_modified_ = v; }
    [[nodiscard]] std::uint32_t Flags() const noexcept { return flags_; }
    void SetFlags(std::uint32_t v) noexcept { flags_ = v; }

    [[nodiscard]] std::int32_t ViewstyleFlags() const noexcept { return viewstyle_flags_; }
    void SetViewstyleFlags(std::int32_t v) noexcept { viewstyle_flags_ = v; }
    [[nodiscard]] ViewStyleColor IdentifierColor() const noexcept { return identifier_color_; }
    void SetIdentifierColor(ViewStyleColor v) noexcept { identifier_color_ = v; }
    [[nodiscard]] double IdentifierHeight() const noexcept { return identifier_height_; }
    void SetIdentifierHeight(double v) noexcept { identifier_height_ = v; }
    [[nodiscard]] ViewStyleColor ArrowSymbolColor() const noexcept { return arrow_symbol_color_; }
    void SetArrowSymbolColor(ViewStyleColor v) noexcept { arrow_symbol_color_ = v; }
    [[nodiscard]] double ArrowSymbolSize() const noexcept { return arrow_symbol_size_; }
    void SetArrowSymbolSize(double v) noexcept { arrow_symbol_size_ = v; }
    [[nodiscard]] ViewStyleColor ViewlabelTextColor() const noexcept {
        return viewlabel_text_color_;
    }
    void SetViewlabelTextColor(ViewStyleColor v) noexcept { viewlabel_text_color_ = v; }
    [[nodiscard]] double ViewlabelTextHeight() const noexcept { return viewlabel_text_height_; }
    void SetViewlabelTextHeight(double v) noexcept { viewlabel_text_height_ = v; }
    [[nodiscard]] std::int32_t ViewlabelAttachment() const noexcept {
        return viewlabel_attachment_;
    }
    void SetViewlabelAttachment(std::int32_t v) noexcept { viewlabel_attachment_ = v; }
    [[nodiscard]] double ViewlabelOffset() const noexcept { return viewlabel_offset_; }
    void SetViewlabelOffset(double v) noexcept { viewlabel_offset_ = v; }
    [[nodiscard]] std::int32_t ViewlabelAlignment() const noexcept { return viewlabel_alignment_; }
    void SetViewlabelAlignment(std::int32_t v) noexcept { viewlabel_alignment_ = v; }

    [[nodiscard]] double ArrowSymbolExtensionLength() const noexcept {
        return arrow_symbol_extension_length_;
    }
    void SetArrowSymbolExtensionLength(double v) noexcept { arrow_symbol_extension_length_ = v; }
    [[nodiscard]] std::int32_t PlaneLinewt() const noexcept { return plane_linewt_; }
    void SetPlaneLinewt(std::int32_t v) noexcept { plane_linewt_ = v; }
    [[nodiscard]] ViewStyleColor PlaneLineColor() const noexcept { return plane_line_color_; }
    void SetPlaneLineColor(ViewStyleColor v) noexcept { plane_line_color_ = v; }
    [[nodiscard]] std::int32_t BendLinewt() const noexcept { return bend_linewt_; }
    void SetBendLinewt(std::int32_t v) noexcept { bend_linewt_ = v; }
    [[nodiscard]] ViewStyleColor BendLineColor() const noexcept { return bend_line_color_; }
    void SetBendLineColor(ViewStyleColor v) noexcept { bend_line_color_ = v; }
    [[nodiscard]] double BendLineLength() const noexcept { return bend_line_length_; }
    void SetBendLineLength(double v) noexcept { bend_line_length_ = v; }
    [[nodiscard]] double EndLineLength() const noexcept { return end_line_length_; }
    void SetEndLineLength(double v) noexcept { end_line_length_ = v; }
    [[nodiscard]] ViewStyleColor HatchColor() const noexcept { return hatch_color_; }
    void SetHatchColor(ViewStyleColor v) noexcept { hatch_color_ = v; }
    [[nodiscard]] ViewStyleColor HatchBgColor() const noexcept { return hatch_bg_color_; }
    void SetHatchBgColor(ViewStyleColor v) noexcept { hatch_bg_color_ = v; }
    [[nodiscard]] double HatchScale() const noexcept { return hatch_scale_; }
    void SetHatchScale(double v) noexcept { hatch_scale_ = v; }
    [[nodiscard]] std::int32_t HatchTransparency() const noexcept { return hatch_transparency_; }
    void SetHatchTransparency(std::int32_t v) noexcept { hatch_transparency_ = v; }
    [[nodiscard]] std::int32_t IdentifierPosition() const noexcept { return identifier_position_; }
    void SetIdentifierPosition(std::int32_t v) noexcept { identifier_position_ = v; }
    [[nodiscard]] double IdentifierOffset() const noexcept { return identifier_offset_; }
    void SetIdentifierOffset(double v) noexcept { identifier_offset_ = v; }
    [[nodiscard]] std::int32_t ArrowPosition() const noexcept { return arrow_position_; }
    void SetArrowPosition(std::int32_t v) noexcept { arrow_position_ = v; }
    [[nodiscard]] double EndLineOvershoot() const noexcept { return end_line_overshoot_; }
    void SetEndLineOvershoot(double v) noexcept { end_line_overshoot_ = v; }
    [[nodiscard]] std::int32_t NumHatchAngles() const noexcept { return num_hatch_angles_; }
    void SetNumHatchAngles(std::int32_t v) noexcept { num_hatch_angles_ = v; }
    [[nodiscard]] const std::vector<double>& HatchAngles() const noexcept { return hatch_angles_; }
    void AddHatchAngle(double v) { hatch_angles_.push_back(v); }

    [[nodiscard]] bool Closed() const noexcept { return closed_; }
    void SetClosed(bool v) noexcept { closed_ = v; }

private:
    std::string description_;
    std::string display_name_;
    std::string exclude_characters_;
    std::string viewlabel_pattern_;
    std::string hatch_pattern_;
    ViewStyleColor identifier_color_;
    ViewStyleColor arrow_symbol_color_;
    ViewStyleColor viewlabel_text_color_;
    ViewStyleColor plane_line_color_;
    ViewStyleColor bend_line_color_;
    ViewStyleColor hatch_color_;
    ViewStyleColor hatch_bg_color_;
    std::vector<double> hatch_angles_;
    double identifier_height_ = 0.0;
    double arrow_symbol_size_ = 0.0;
    double viewlabel_text_height_ = 0.0;
    double viewlabel_offset_ = 0.0;
    double arrow_symbol_extension_length_ = 0.0;
    double bend_line_length_ = 0.0;
    double end_line_length_ = 0.0;
    double hatch_scale_ = 1.0;
    double identifier_offset_ = 0.0;
    double end_line_overshoot_ = 0.0;
    std::uint32_t flags_ = 0;
    std::int32_t viewstyle_flags_ = -1;
    std::int32_t viewlabel_attachment_ = 0;
    std::int32_t viewlabel_alignment_ = 0;
    std::int32_t plane_linewt_ = 0;
    std::int32_t bend_linewt_ = 0;
    std::int32_t hatch_transparency_ = 0;
    std::int32_t identifier_position_ = 0;
    std::int32_t arrow_position_ = 0;
    std::int32_t num_hatch_angles_ = 0;
    bool is_modified_ = false;
    bool closed_ = false;
};

class DetailViewStyleObject final : public Entity {
public:
    explicit DetailViewStyleObject(std::uint64_t handle = 0) noexcept
        : Entity(handle, EntityType::kDetailViewStyle) {}

    [[nodiscard]] Box3 Bounds() const override { return Box3{}; }
    [[nodiscard]] bool HitTest(const Vec3& , double ) const override {
        return false;
    }
    EditStatus Translate(const Vec3& ) override {
        return EditStatus::Fail("DetailViewStyleObject 是对象侧记录，无几何可平移");
    }

    [[nodiscard]] const std::string& Description() const noexcept { return description_; }
    void SetDescription(std::string v) { description_ = std::move(v); }
    [[nodiscard]] const std::string& DisplayName() const noexcept { return display_name_; }
    void SetDisplayName(std::string v) { display_name_ = std::move(v); }
    [[nodiscard]] const std::string& ExcludeCharacters() const noexcept {
        return exclude_characters_;
    }
    void SetExcludeCharacters(std::string v) { exclude_characters_ = std::move(v); }
    [[nodiscard]] const std::string& ViewlabelPattern() const noexcept {
        return viewlabel_pattern_;
    }
    void SetViewlabelPattern(std::string v) { viewlabel_pattern_ = std::move(v); }

    [[nodiscard]] bool IsModified() const noexcept { return is_modified_; }
    void SetIsModified(bool v) noexcept { is_modified_ = v; }
    [[nodiscard]] std::uint32_t Flags() const noexcept { return flags_; }
    void SetFlags(std::uint32_t v) noexcept { flags_ = v; }
    [[nodiscard]] std::int32_t ViewstyleFlags() const noexcept { return viewstyle_flags_; }
    void SetViewstyleFlags(std::int32_t v) noexcept { viewstyle_flags_ = v; }
    [[nodiscard]] ViewStyleColor IdentifierColor() const noexcept { return identifier_color_; }
    void SetIdentifierColor(ViewStyleColor v) noexcept { identifier_color_ = v; }
    [[nodiscard]] double IdentifierHeight() const noexcept { return identifier_height_; }
    void SetIdentifierHeight(double v) noexcept { identifier_height_ = v; }
    [[nodiscard]] double IdentifierOffset() const noexcept { return identifier_offset_; }
    void SetIdentifierOffset(double v) noexcept { identifier_offset_ = v; }

    [[nodiscard]] std::uint8_t IdentifierPlacement() const noexcept {
        return identifier_placement_;
    }
    void SetIdentifierPlacement(std::uint8_t v) noexcept { identifier_placement_ = v; }
    [[nodiscard]] ViewStyleColor ArrowSymbolColor() const noexcept { return arrow_symbol_color_; }
    void SetArrowSymbolColor(ViewStyleColor v) noexcept { arrow_symbol_color_ = v; }
    [[nodiscard]] double ArrowSymbolSize() const noexcept { return arrow_symbol_size_; }
    void SetArrowSymbolSize(double v) noexcept { arrow_symbol_size_ = v; }
    [[nodiscard]] ViewStyleColor ViewlabelTextColor() const noexcept {
        return viewlabel_text_color_;
    }
    void SetViewlabelTextColor(ViewStyleColor v) noexcept { viewlabel_text_color_ = v; }
    [[nodiscard]] double ViewlabelTextHeight() const noexcept { return viewlabel_text_height_; }
    void SetViewlabelTextHeight(double v) noexcept { viewlabel_text_height_ = v; }
    [[nodiscard]] std::int32_t ViewlabelAttachment() const noexcept {
        return viewlabel_attachment_;
    }
    void SetViewlabelAttachment(std::int32_t v) noexcept { viewlabel_attachment_ = v; }
    [[nodiscard]] double ViewlabelOffset() const noexcept { return viewlabel_offset_; }
    void SetViewlabelOffset(double v) noexcept { viewlabel_offset_ = v; }
    [[nodiscard]] std::int32_t ViewlabelAlignment() const noexcept { return viewlabel_alignment_; }
    void SetViewlabelAlignment(std::int32_t v) noexcept { viewlabel_alignment_ = v; }

    [[nodiscard]] std::int32_t BoundaryLinewt() const noexcept { return boundary_linewt_; }
    void SetBoundaryLinewt(std::int32_t v) noexcept { boundary_linewt_ = v; }
    [[nodiscard]] ViewStyleColor BoundaryLineColor() const noexcept { return boundary_line_color_; }
    void SetBoundaryLineColor(ViewStyleColor v) noexcept { boundary_line_color_ = v; }
    [[nodiscard]] std::int32_t ConnectionLinewt() const noexcept { return connection_linewt_; }
    void SetConnectionLinewt(std::int32_t v) noexcept { connection_linewt_ = v; }
    [[nodiscard]] ViewStyleColor ConnectionLineColor() const noexcept {
        return connection_line_color_;
    }
    void SetConnectionLineColor(ViewStyleColor v) noexcept { connection_line_color_ = v; }
    [[nodiscard]] std::int32_t BorderlineLinewt() const noexcept { return borderline_linewt_; }
    void SetBorderlineLinewt(std::int32_t v) noexcept { borderline_linewt_ = v; }
    [[nodiscard]] ViewStyleColor BorderlineColor() const noexcept { return borderline_color_; }
    void SetBorderlineColor(ViewStyleColor v) noexcept { borderline_color_ = v; }

    [[nodiscard]] std::uint8_t ModelEdge() const noexcept { return model_edge_; }
    void SetModelEdge(std::uint8_t v) noexcept { model_edge_ = v; }

    [[nodiscard]] bool Closed() const noexcept { return closed_; }
    void SetClosed(bool v) noexcept { closed_ = v; }

private:
    std::string description_;
    std::string display_name_;
    std::string exclude_characters_;
    std::string viewlabel_pattern_;
    ViewStyleColor identifier_color_;
    ViewStyleColor arrow_symbol_color_;
    ViewStyleColor viewlabel_text_color_;
    ViewStyleColor boundary_line_color_;
    ViewStyleColor connection_line_color_;
    ViewStyleColor borderline_color_;
    double identifier_height_ = 0.0;
    double identifier_offset_ = 0.0;
    double arrow_symbol_size_ = 0.0;
    double viewlabel_text_height_ = 0.0;
    double viewlabel_offset_ = 0.0;
    std::uint32_t flags_ = 0;
    std::int32_t viewstyle_flags_ = -1;
    std::uint8_t identifier_placement_ = 0;
    std::uint8_t model_edge_ = 0;
    std::int32_t viewlabel_attachment_ = 0;
    std::int32_t viewlabel_alignment_ = 0;
    std::int32_t boundary_linewt_ = 0;
    std::int32_t connection_linewt_ = 0;
    std::int32_t borderline_linewt_ = 0;
    bool is_modified_ = false;
    bool closed_ = false;
};

}
