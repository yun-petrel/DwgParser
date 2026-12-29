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
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "dwg/core/model/entity.hpp"
#include "dwg/core/model/entity_visitor.hpp"

namespace dwg::core {

enum class SymbolTableKind : std::uint8_t {
    kBlock,
    kLayer,
    kStyle,
    kLtype,
    kView,
    kUcs,
    kVport,
    kAppid,
    kDimstyle,
    kVx,
};

inline std::string_view SymbolTableKindName(SymbolTableKind kind) noexcept {
    switch (kind) {
        case SymbolTableKind::kBlock: return "BlockControl";
        case SymbolTableKind::kLayer: return "LayerControl";
        case SymbolTableKind::kStyle: return "StyleControl";
        case SymbolTableKind::kLtype: return "LtypeControl";
        case SymbolTableKind::kView: return "ViewControl";
        case SymbolTableKind::kUcs: return "UcsControl";
        case SymbolTableKind::kVport: return "VportControl";
        case SymbolTableKind::kAppid: return "AppidControl";
        case SymbolTableKind::kDimstyle: return "DimstyleControl";
        case SymbolTableKind::kVx: return "VxControl";
    }
    return "Unknown";
}

inline std::optional<SymbolTableKind> SymbolTableKindOfControl(std::int16_t type_code) noexcept {
    switch (type_code) {
        case 0x30: return SymbolTableKind::kBlock;
        case 0x32: return SymbolTableKind::kLayer;
        case 0x34: return SymbolTableKind::kStyle;
        case 0x38: return SymbolTableKind::kLtype;
        case 0x3C: return SymbolTableKind::kView;
        case 0x3E: return SymbolTableKind::kUcs;
        case 0x40: return SymbolTableKind::kVport;
        case 0x42: return SymbolTableKind::kAppid;
        case 0x44: return SymbolTableKind::kDimstyle;
        case 0x46: return SymbolTableKind::kVx;
        default: return std::nullopt;
    }
}

[[nodiscard]] constexpr bool IsSymbolTableControlCode(std::int16_t type_code) noexcept {
    return type_code == 0x30 || type_code == 0x32 || type_code == 0x34 || type_code == 0x38 ||
           type_code == 0x3C || type_code == 0x3E || type_code == 0x40 || type_code == 0x42 ||
           type_code == 0x44 || type_code == 0x46;
}

constexpr std::int16_t kLayerRecordTypeCode = 0x33;

constexpr std::int16_t kBlockHeaderTypeCode = 0x31;

constexpr std::int16_t kLtypeRecordTypeCode = 0x39;

constexpr std::int16_t kStyleRecordTypeCode = 0x35;

constexpr std::int16_t kDimStyleRecordTypeCode = 0x45;

constexpr std::int16_t kLayoutTypeCode = 0x52;

constexpr std::int16_t kVportTypeCode = 0x41;

constexpr std::int16_t kAppidRecordTypeCode = 0x43;

constexpr std::int16_t kMLineStyleRecordTypeCode = 0x49;

class SymbolTableControlObject final : public Entity {
public:
    SymbolTableControlObject(std::uint64_t handle, SymbolTableKind kind, std::int16_t type_code)
        : Entity(handle, EntityType::kSymbolTableControl),
          kind_(kind),
          type_code_(type_code) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] std::int16_t DwgTypeCode() const noexcept { return type_code_; }

    [[nodiscard]] Box3 Bounds() const override { return Box3{}; }
    [[nodiscard]] bool HitTest(const Vec3& , double ) const override {
        return false;
    }
    EditStatus Translate(const Vec3& ) override {
        return EditStatus::Fail("符号表控制对象无几何可平移");
    }

    [[nodiscard]] SymbolTableKind Kind() const noexcept { return kind_; }

    [[nodiscard]] std::int64_t DeclaredEntries() const noexcept { return num_entries_; }
    void SetDeclaredEntries(std::int64_t v) noexcept { num_entries_ = v; }

    [[nodiscard]] const std::vector<EntityHandle>& Entries() const noexcept { return entries_; }
    void SetEntries(std::vector<EntityHandle> v) { entries_ = std::move(v); }

    [[nodiscard]] const std::vector<EntityHandle>& ExtraRefs() const noexcept { return extra_refs_; }
    void SetExtraRefs(std::vector<EntityHandle> v) { extra_refs_ = std::move(v); }

    [[nodiscard]] std::int32_t NumMoreHandles() const noexcept { return num_more_handles_; }
    void SetNumMoreHandles(std::int32_t v) noexcept { num_more_handles_ = v; }

    [[nodiscard]] bool HasStrings() const noexcept { return has_strings_; }
    void SetHasStrings(bool v) noexcept { has_strings_ = v; }

    [[nodiscard]] bool Closed() const noexcept { return closed_; }
    void SetClosed(bool v) noexcept { closed_ = v; }

    [[nodiscard]] bool EntriesClosed() const noexcept { return entries_closed_; }
    void SetEntriesClosed(bool v) noexcept { entries_closed_ = v; }

private:
    SymbolTableKind kind_;
    std::int16_t type_code_ = 0;
    std::int64_t num_entries_ = -1;
    std::vector<EntityHandle> entries_;
    std::vector<EntityHandle> extra_refs_;
    std::int32_t num_more_handles_ = -1;
    bool has_strings_ = false;
    bool closed_ = false;
    bool entries_closed_ = false;
};

class LayerRecordObject final : public Entity {
public:
    LayerRecordObject(std::uint64_t handle, std::int16_t type_code)
        : Entity(handle, EntityType::kLayerRecord), type_code_(type_code) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] std::int16_t DwgTypeCode() const noexcept { return type_code_; }

    [[nodiscard]] Box3 Bounds() const override { return Box3{}; }
    [[nodiscard]] bool HitTest(const Vec3& , double ) const override {
        return false;
    }
    EditStatus Translate(const Vec3& ) override {
        return EditStatus::Fail("LAYER 表记录无几何可平移");
    }

    [[nodiscard]] const std::string& Name() const noexcept { return name_; }
    void SetName(std::string v) { name_ = std::move(v); }

    [[nodiscard]] bool HasColor() const noexcept { return has_color_; }
    [[nodiscard]] std::int32_t Color() const noexcept { return color_; }
    void SetColor(std::int32_t aci) noexcept {
        has_color_ = true;
        color_ = aci;
    }

    [[nodiscard]] std::uint32_t TrueColor() const noexcept { return true_color_; }
    void SetTrueColor(std::uint32_t v) noexcept { true_color_ = v; }

    [[nodiscard]] bool Frozen() const noexcept { return frozen_; }
    void SetFrozen(bool v) noexcept { frozen_ = v; }
    [[nodiscard]] bool Off() const noexcept { return off_; }
    void SetOff(bool v) noexcept { off_ = v; }
    [[nodiscard]] bool FrozenInNew() const noexcept { return frozen_in_new_; }
    void SetFrozenInNew(bool v) noexcept { frozen_in_new_ = v; }
    [[nodiscard]] bool Locked() const noexcept { return locked_; }
    void SetLocked(bool v) noexcept { locked_ = v; }

    [[nodiscard]] std::optional<bool> PlotFlag() const noexcept { return plot_flag_; }
    void SetPlotFlag(bool v) noexcept { plot_flag_ = v; }

    [[nodiscard]] bool IsVisible() const noexcept { return !off_ && !frozen_; }

    [[nodiscard]] std::optional<std::int32_t> LineWeightRaw() const noexcept {
        return line_weight_raw_;
    }
    void SetLineWeightRaw(std::int32_t v) noexcept { line_weight_raw_ = v; }

    [[nodiscard]] bool XrefRef() const noexcept { return xref_ref_; }
    void SetXrefRef(bool v) noexcept { xref_ref_ = v; }
    [[nodiscard]] std::int32_t XrefResolved() const noexcept { return xref_resolved_; }
    void SetXrefResolved(std::int32_t v) noexcept { xref_resolved_ = v; }
    [[nodiscard]] bool XrefDep() const noexcept { return xref_dep_; }
    void SetXrefDep(bool v) noexcept { xref_dep_ = v; }

    [[nodiscard]] std::int32_t Dxf70() const noexcept { return dxf70_; }
    void RecomputeDxf70() noexcept {
        dxf70_ = (frozen_ ? 1 : 0) | (frozen_in_new_ ? 2 : 0) | (locked_ ? 4 : 0) |
                 (xref_ref_ ? 16 : 0) | (xref_resolved_ != 0 ? 32 : 0) | (xref_dep_ ? 64 : 0);
    }

    [[nodiscard]] bool StopClosed() const noexcept { return stop_closed_; }
    void SetStopClosed(bool v) noexcept { stop_closed_ = v; }

    [[nodiscard]] EntityHandle LtypeHandle() const noexcept { return ltype_handle_; }
    void SetLtypeHandle(EntityHandle h) noexcept { ltype_handle_ = h; }

    [[nodiscard]] EntityHandle PlotStyleHandle() const noexcept { return plot_style_handle_; }
    void SetPlotStyleHandle(EntityHandle h) noexcept { plot_style_handle_ = h; }

    [[nodiscard]] EntityHandle MaterialHandle() const noexcept { return material_handle_; }
    void SetMaterialHandle(EntityHandle h) noexcept { material_handle_ = h; }

    [[nodiscard]] EntityHandle VisualStyleHandle() const noexcept { return visual_style_handle_; }
    void SetVisualStyleHandle(EntityHandle h) noexcept { visual_style_handle_ = h; }

private:
    std::int16_t type_code_ = 0;
    std::string name_;
    EntityHandle ltype_handle_ = 0;
    EntityHandle plot_style_handle_ = 0;
    EntityHandle material_handle_ = 0;
    EntityHandle visual_style_handle_ = 0;
    bool has_color_ = false;
    std::int32_t color_ = 0;
    std::uint32_t true_color_ = 0;
    bool frozen_ = false;
    bool off_ = false;
    bool frozen_in_new_ = false;
    bool locked_ = false;
    std::optional<bool> plot_flag_;
    std::optional<std::int32_t> line_weight_raw_;
    bool xref_ref_ = false;
    std::int32_t xref_resolved_ = 0;
    bool xref_dep_ = false;
    std::int32_t dxf70_ = 0;
    bool stop_closed_ = false;
};

class BlockHeaderObject final : public Entity {
public:
    BlockHeaderObject(std::uint64_t handle, std::int16_t type_code)
        : Entity(handle, EntityType::kBlockHeaderRecord), type_code_(type_code) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] std::int16_t DwgTypeCode() const noexcept { return type_code_; }

    [[nodiscard]] Box3 Bounds() const override { return Box3{}; }
    [[nodiscard]] bool HitTest(const Vec3& , double ) const override {
        return false;
    }
    EditStatus Translate(const Vec3& ) override {
        return EditStatus::Fail("BLOCK_HEADER 表记录无几何可平移");
    }

    [[nodiscard]] const std::string& Name() const noexcept { return name_; }
    void SetName(std::string v) { name_ = std::move(v); }

    [[nodiscard]] bool Anonymous() const noexcept { return anonymous_; }
    void SetAnonymous(bool v) noexcept { anonymous_ = v; }

    [[nodiscard]] const Vec3& BasePoint() const noexcept { return base_point_; }
    void SetBasePoint(const Vec3& v) noexcept { base_point_ = v; }

    [[nodiscard]] std::int64_t NumOwned() const noexcept { return num_owned_; }
    void SetNumOwned(std::int64_t v) noexcept { num_owned_ = v; }

    [[nodiscard]] const std::vector<std::uint64_t>& OwnedHandles() const noexcept {
        return owned_handles_;
    }
    void SetOwnedHandles(std::vector<std::uint64_t> v) {
        owned_handles_ = std::move(v);
        owned_resolved_ = true;
    }
    [[nodiscard]] bool OwnedResolved() const noexcept { return owned_resolved_; }

    [[nodiscard]] std::int64_t NumInserts() const noexcept { return num_inserts_; }
    void SetNumInserts(std::int64_t v) noexcept { num_inserts_ = v; }

    [[nodiscard]] const std::string& XrefPathName() const noexcept { return xref_path_name_; }
    void SetXrefPathName(std::string v) { xref_path_name_ = std::move(v); }
    [[nodiscard]] const std::string& Description() const noexcept { return description_; }
    void SetDescription(std::string v) { description_ = std::move(v); }

    [[nodiscard]] std::int64_t PreviewSize() const noexcept { return preview_size_; }
    void SetPreviewSize(std::int64_t v) noexcept { preview_size_ = v; }

    [[nodiscard]] bool HasAttrs() const noexcept { return has_attrs_; }
    void SetHasAttrs(bool v) noexcept { has_attrs_ = v; }
    [[nodiscard]] bool BlkIsXref() const noexcept { return blk_is_xref_; }
    void SetBlkIsXref(bool v) noexcept { blk_is_xref_ = v; }
    [[nodiscard]] bool XrefOverlaid() const noexcept { return xref_overlaid_; }
    void SetXrefOverlaid(bool v) noexcept { xref_overlaid_ = v; }
    [[nodiscard]] bool XrefLoaded() const noexcept { return xref_loaded_; }
    void SetXrefLoaded(bool v) noexcept { xref_loaded_ = v; }

    [[nodiscard]] bool XrefRef() const noexcept { return xref_ref_; }
    void SetXrefRef(bool v) noexcept { xref_ref_ = v; }
    [[nodiscard]] std::int32_t XrefResolved() const noexcept { return xref_resolved_; }
    void SetXrefResolved(std::int32_t v) noexcept { xref_resolved_ = v; }
    [[nodiscard]] bool XrefDep() const noexcept { return xref_dep_; }
    void SetXrefDep(bool v) noexcept { xref_dep_ = v; }

    [[nodiscard]] std::optional<std::int32_t> InsertUnits() const noexcept { return insert_units_; }
    void SetInsertUnits(std::int32_t v) noexcept { insert_units_ = v; }
    [[nodiscard]] std::optional<bool> Explodable() const noexcept { return explodable_; }
    void SetExplodable(bool v) noexcept { explodable_ = v; }
    [[nodiscard]] std::optional<std::uint8_t> BlockScaling() const noexcept { return block_scaling_; }
    void SetBlockScaling(std::uint8_t v) noexcept { block_scaling_ = v; }

    [[nodiscard]] bool Closed() const noexcept { return closed_; }
    void SetClosed(bool v) noexcept { closed_ = v; }

private:
    std::int16_t type_code_ = 0;
    std::string name_;
    bool anonymous_ = false;
    Vec3 base_point_;
    std::int64_t num_owned_ = -1;
    std::vector<std::uint64_t> owned_handles_;
    bool owned_resolved_ = false;
    std::int64_t num_inserts_ = -1;
    std::string xref_path_name_;
    std::string description_;
    std::int64_t preview_size_ = -1;
    bool has_attrs_ = false;
    bool blk_is_xref_ = false;
    bool xref_overlaid_ = false;
    bool xref_loaded_ = false;
    bool xref_ref_ = false;
    std::int32_t xref_resolved_ = 0;
    bool xref_dep_ = false;
    std::optional<std::int32_t> insert_units_;
    std::optional<bool> explodable_;
    std::optional<std::uint8_t> block_scaling_;
    bool closed_ = false;
};

struct LtypeDash {
    double length = 0;
    std::int16_t complex_shapecode = 0;
    double x_offset = 0;
    double y_offset = 0;
    double scale = 0;
    double rotation = 0;
    std::int16_t shape_flag = 0;
};

class LtypeRecordObject final : public Entity {
public:
    LtypeRecordObject(std::uint64_t handle, std::int16_t type_code)
        : Entity(handle, EntityType::kLtypeRecord), type_code_(type_code) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] std::int16_t DwgTypeCode() const noexcept { return type_code_; }

    [[nodiscard]] Box3 Bounds() const override { return Box3{}; }
    [[nodiscard]] bool HitTest(const Vec3& , double ) const override {
        return false;
    }
    EditStatus Translate(const Vec3& ) override {
        return EditStatus::Fail("LTYPE 表记录无几何可平移");
    }

    [[nodiscard]] const std::string& Name() const noexcept { return name_; }
    void SetName(std::string v) { name_ = std::move(v); }
    [[nodiscard]] const std::string& Description() const noexcept { return description_; }
    void SetDescription(std::string v) { description_ = std::move(v); }

    [[nodiscard]] bool XrefRef() const noexcept { return xref_ref_; }
    void SetXrefRef(bool v) noexcept { xref_ref_ = v; }
    [[nodiscard]] std::int32_t XrefResolved() const noexcept { return xref_resolved_; }
    void SetXrefResolved(std::int32_t v) noexcept { xref_resolved_ = v; }
    [[nodiscard]] bool XrefDep() const noexcept { return xref_dep_; }
    void SetXrefDep(bool v) noexcept { xref_dep_ = v; }

    [[nodiscard]] double PatternLen() const noexcept { return pattern_len_; }
    void SetPatternLen(double v) noexcept { pattern_len_ = v; }

    [[nodiscard]] std::uint8_t Alignment() const noexcept { return alignment_; }
    void SetAlignment(std::uint8_t v) noexcept { alignment_ = v; }

    [[nodiscard]] int NumDashes() const noexcept { return num_dashes_; }
    void SetNumDashes(int v) noexcept { num_dashes_ = v; }

    [[nodiscard]] const std::vector<LtypeDash>& Dashes() const noexcept { return dashes_; }
    void AddDash(const LtypeDash& d) { dashes_.push_back(d); }

    [[nodiscard]] bool HasText() const noexcept { return has_text_; }
    void SetHasText(bool v) noexcept { has_text_ = v; }

    [[nodiscard]] bool Closed() const noexcept { return closed_; }
    void SetClosed(bool v) noexcept { closed_ = v; }

private:
    std::int16_t type_code_ = 0;
    std::string name_;
    std::string description_;
    bool xref_ref_ = false;
    std::int32_t xref_resolved_ = 0;
    bool xref_dep_ = false;
    double pattern_len_ = 0;
    std::uint8_t alignment_ = 0;
    int num_dashes_ = -1;
    std::vector<LtypeDash> dashes_;
    bool has_text_ = false;
    bool closed_ = false;
};

class StyleRecordObject final : public Entity {
public:
    StyleRecordObject(std::uint64_t handle, std::int16_t type_code)
        : Entity(handle, EntityType::kStyleRecord), type_code_(type_code) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] std::int16_t DwgTypeCode() const noexcept { return type_code_; }

    [[nodiscard]] Box3 Bounds() const override { return Box3{}; }
    [[nodiscard]] bool HitTest(const Vec3& , double ) const override {
        return false;
    }
    EditStatus Translate(const Vec3& ) override {
        return EditStatus::Fail("STYLE 表记录无几何可平移");
    }

    [[nodiscard]] const std::string& Name() const noexcept { return name_; }
    void SetName(std::string v) { name_ = std::move(v); }

    [[nodiscard]] bool XrefRef() const noexcept { return xref_ref_; }
    void SetXrefRef(bool v) noexcept { xref_ref_ = v; }
    [[nodiscard]] std::int32_t XrefResolved() const noexcept { return xref_resolved_; }
    void SetXrefResolved(std::int32_t v) noexcept { xref_resolved_ = v; }
    [[nodiscard]] bool XrefDep() const noexcept { return xref_dep_; }
    void SetXrefDep(bool v) noexcept { xref_dep_ = v; }

    [[nodiscard]] bool IsShape() const noexcept { return is_shape_; }
    void SetIsShape(bool v) noexcept { is_shape_ = v; }
    [[nodiscard]] bool IsVertical() const noexcept { return is_vertical_; }
    void SetIsVertical(bool v) noexcept { is_vertical_ = v; }

    [[nodiscard]] double FixedHeight() const noexcept { return fixed_height_; }
    void SetFixedHeight(double v) noexcept { fixed_height_ = v; }

    [[nodiscard]] double WidthFactor() const noexcept { return width_factor_; }
    void SetWidthFactor(double v) noexcept { width_factor_ = v; }

    [[nodiscard]] double ObliqueAngle() const noexcept { return oblique_angle_; }
    void SetObliqueAngle(double v) noexcept { oblique_angle_ = v; }

    [[nodiscard]] std::int32_t Generation() const noexcept { return generation_; }
    void SetGeneration(std::int32_t v) noexcept { generation_ = v; }

    [[nodiscard]] double LastHeight() const noexcept { return last_height_; }
    void SetLastHeight(double v) noexcept { last_height_ = v; }

    [[nodiscard]] const std::string& FontFile() const noexcept { return font_file_; }
    void SetFontFile(std::string v) { font_file_ = std::move(v); }
    [[nodiscard]] const std::string& BigfontFile() const noexcept { return bigfont_file_; }
    void SetBigfontFile(std::string v) { bigfont_file_ = std::move(v); }

    [[nodiscard]] bool Closed() const noexcept { return closed_; }
    void SetClosed(bool v) noexcept { closed_ = v; }

private:
    std::int16_t type_code_ = 0;
    std::string name_;
    bool xref_ref_ = false;
    std::int32_t xref_resolved_ = 0;
    bool xref_dep_ = false;
    bool is_shape_ = false;
    bool is_vertical_ = false;
    double fixed_height_ = 0;
    double width_factor_ = 1.0;
    double oblique_angle_ = 0;
    std::int32_t generation_ = 0;
    double last_height_ = 0;
    std::string font_file_;
    std::string bigfont_file_;
    bool closed_ = false;
};

struct DimStyleData {
    std::string name;
    std::string dimpost;
    std::string dimapost;
    std::string dimaltmzs;
    std::string dimmzs;
    bool xref_ref = false;
    std::int32_t xref_resolved = 0;
    bool xref_dep = false;

    double dimscale = 0;
    double dimasz = 0;
    double dimexo = 0;
    double dimdli = 0;
    double dimexe = 0;
    double dimrnd = 0;
    double dimdle = 0;
    double dimtp = 0;
    double dimtm = 0;

    double dimfxl = 0;
    double dimjogang = 0;
    std::int32_t dimtfill = 0;
    std::int32_t dimtfillclr = 0;

    bool dimtol = false;
    bool dimlim = false;
    bool dimtih = false;
    bool dimtoh = false;
    bool dimse1 = false;
    bool dimse2 = false;
    std::int32_t dimtad = 0;
    std::int32_t dimzin = 0;
    std::int32_t dimazin = 0;

    std::int32_t dimarcsym = 0;

    double dimtxt = 0;
    double dimcen = 0;
    double dimtsz = 0;
    double dimaltf = 0;
    double dimlfac = 0;
    double dimtvp = 0;
    double dimtfac = 0;
    double dimgap = 0;
    double dimaltrnd = 0;
    bool dimalt = false;
    std::int32_t dimaltd = 0;

    bool dimtofl = false;
    bool dimsah = false;
    bool dimtix = false;
    bool dimsoxd = false;
    std::int32_t dimclrd = 0;
    std::int32_t dimclre = 0;
    std::int32_t dimclrt = 0;
    std::int32_t dimadec = 0;
    std::int32_t dimdec = 0;
    std::int32_t dimtdec = 0;
    std::int32_t dimaltu = 0;
    std::int32_t dimalttd = 0;
    std::int32_t dimaunit = 0;
    std::int32_t dimfrac = 0;
    std::int32_t dimlunit = 0;
    std::int32_t dimdsep = 0;
    std::int32_t dimtmove = 0;

    std::int32_t dimjust = 0;
    bool dimsd1 = false;
    bool dimsd2 = false;
    std::int32_t dimtolj = 0;
    std::int32_t dimtzin = 0;
    std::int32_t dimaltz = 0;
    std::int32_t dimalttz = 0;
    bool dimupt = false;
    std::int32_t dimatfit = 0;
    bool dimfxlon = false;
    std::int32_t dimlwd = 0;
    std::int32_t dimlwe = 0;
    bool flag0 = false;

    bool dimtxtdirection = false;
    double dimaltmzf = 0;
    double dimmzf = 0;
};

class DimStyleRecordObject final : public Entity {
public:
    DimStyleRecordObject(std::uint64_t handle, std::int16_t type_code)
        : Entity(handle, EntityType::kDimStyleRecord), type_code_(type_code) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] std::int16_t DwgTypeCode() const noexcept { return type_code_; }

    [[nodiscard]] Box3 Bounds() const override { return Box3{}; }
    [[nodiscard]] bool HitTest(const Vec3& , double ) const override {
        return false;
    }
    EditStatus Translate(const Vec3& ) override {
        return EditStatus::Fail("DIMSTYLE 表记录无几何可平移");
    }

    [[nodiscard]] const DimStyleData& Data() const noexcept { return data_; }
    DimStyleData& Data() noexcept { return data_; }

    [[nodiscard]] bool Closed() const noexcept { return closed_; }
    void SetClosed(bool v) noexcept { closed_ = v; }

private:
    std::int16_t type_code_ = 0;
    DimStyleData data_;
    bool closed_ = false;
};

class LayoutRecordObject final : public Entity {
public:
    LayoutRecordObject(std::uint64_t handle, std::int16_t type_code)
        : Entity(handle, EntityType::kLayoutRecord), type_code_(type_code) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] std::int16_t DwgTypeCode() const noexcept { return type_code_; }

    [[nodiscard]] Box3 Bounds() const override { return Box3{}; }
    [[nodiscard]] bool HitTest(const Vec3& , double ) const override {
        return false;
    }
    EditStatus Translate(const Vec3& ) override {
        return EditStatus::Fail("LAYOUT 对象记录无几何可平移");
    }

    [[nodiscard]] const std::string& PrinterCfgFile() const noexcept { return printer_cfg_file_; }
    void SetPrinterCfgFile(std::string v) { printer_cfg_file_ = std::move(v); }
    [[nodiscard]] const std::string& PaperSize() const noexcept { return paper_size_; }
    void SetPaperSize(std::string v) { paper_size_ = std::move(v); }
    [[nodiscard]] const std::string& CanonicalMediaName() const noexcept { return canonical_media_name_; }
    void SetCanonicalMediaName(std::string v) { canonical_media_name_ = std::move(v); }
    [[nodiscard]] const std::string& Stylesheet() const noexcept { return stylesheet_; }
    void SetStylesheet(std::string v) { stylesheet_ = std::move(v); }
    [[nodiscard]] const std::string& LayoutName() const noexcept { return layout_name_; }
    void SetLayoutName(std::string v) { layout_name_ = std::move(v); }

    [[nodiscard]] bool XrefRef() const noexcept { return xref_ref_; }
    void SetXrefRef(bool v) noexcept { xref_ref_ = v; }
    [[nodiscard]] std::int32_t XrefResolved() const noexcept { return xref_resolved_; }
    void SetXrefResolved(std::int32_t v) noexcept { xref_resolved_ = v; }
    [[nodiscard]] bool XrefDep() const noexcept { return xref_dep_; }
    void SetXrefDep(bool v) noexcept { xref_dep_ = v; }

    [[nodiscard]] std::int32_t TabOrder() const noexcept { return tab_order_; }
    void SetTabOrder(std::int32_t v) noexcept { tab_order_ = v; }
    [[nodiscard]] std::int32_t LayoutFlags() const noexcept { return layout_flags_; }
    void SetLayoutFlags(std::int32_t v) noexcept { layout_flags_ = v; }
    [[nodiscard]] const Vec3& ExtMin() const noexcept { return ext_min_; }
    void SetExtMin(const Vec3& v) noexcept { ext_min_ = v; }
    [[nodiscard]] const Vec3& ExtMax() const noexcept { return ext_max_; }
    void SetExtMax(const Vec3& v) noexcept { ext_max_ = v; }

    [[nodiscard]] std::int64_t NumViewports() const noexcept { return num_viewports_; }
    void SetNumViewports(std::int64_t v) noexcept { num_viewports_ = v; }

    [[nodiscard]] const std::vector<std::uint64_t>& TailRefs() const noexcept { return tail_refs_; }
    void SetTailRefs(std::vector<std::uint64_t> v) { tail_refs_ = std::move(v); }

    [[nodiscard]] bool Closed() const noexcept { return closed_; }
    void SetClosed(bool v) noexcept { closed_ = v; }

    [[nodiscard]] std::int64_t LayoutNameBit() const noexcept { return layout_name_bit_; }
    void SetLayoutNameBit(std::int64_t v) noexcept { layout_name_bit_ = v; }

    [[nodiscard]] std::uint64_t BlockHeaderRef() const noexcept { return block_header_ref_; }
    void SetBlockHeaderRef(std::uint64_t v) noexcept { block_header_ref_ = v; }

private:
    std::int16_t type_code_ = 0;
    std::string printer_cfg_file_;
    std::string paper_size_;
    std::string canonical_media_name_;
    std::string stylesheet_;
    std::string layout_name_;
    std::int64_t layout_name_bit_ = -1;
    std::uint64_t block_header_ref_ = 0;
    bool xref_ref_ = false;
    std::int32_t xref_resolved_ = 0;
    bool xref_dep_ = false;
    std::int32_t tab_order_ = 0;
    std::int32_t layout_flags_ = 0;
    Vec3 ext_min_{};
    Vec3 ext_max_{};
    std::int64_t num_viewports_ = -1;
    std::vector<std::uint64_t> tail_refs_;
    bool closed_ = false;
};

struct VportAuxFields {
    Vec3 view_target{};
    Vec3 view_direction{};
    Vec2 lower_left{};
    Vec2 upper_right{};

    bool ucs_follow = false;
    bool fast_zoom = false;
    std::int32_t ucs_icon = 0;
    bool grid_mode = false;
    Vec2 grid_unit{};

    bool snap_mode = false;
    bool snap_style = false;
    std::int32_t snap_isopair = 0;
    double snap_angle = 0.0;
    Vec2 snap_base{};
    Vec2 snap_unit{};

    bool ucs_at_origin = false;
    bool ucs_vp = false;
    Vec3 ucs_origin{};
    Vec3 ucs_x_dir{};
    Vec3 ucs_y_dir{};
    double ucs_elevation = 0.0;
    std::int32_t ucs_ortho_view = 0;

    bool use_default_lights = false;
    std::int32_t default_lighting_type = 0;
    double brightness = 0.0;
    double contrast = 0.0;
    std::int32_t ambient_color_index = 0;
    std::uint32_t ambient_color_rgb = 0;
    std::uint8_t ambient_color_flag = 0;
};

class VportRecordObject final : public Entity {
public:
    VportRecordObject(std::uint64_t handle, std::int16_t type_code)
        : Entity(handle, EntityType::kVportRecord), type_code_(type_code) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] std::int16_t DwgTypeCode() const noexcept { return type_code_; }

    [[nodiscard]] Box3 Bounds() const override { return Box3{}; }
    [[nodiscard]] bool HitTest(const Vec3& , double ) const override {
        return false;
    }
    EditStatus Translate(const Vec3& ) override {
        return EditStatus::Fail("VPORT 表记录无几何可平移");
    }

    [[nodiscard]] const std::string& Name() const noexcept { return name_; }
    void SetName(std::string v) { name_ = std::move(v); }

    [[nodiscard]] bool XrefRef() const noexcept { return xref_ref_; }
    void SetXrefRef(bool v) noexcept { xref_ref_ = v; }
    [[nodiscard]] std::int32_t XrefResolved() const noexcept { return xref_resolved_; }
    void SetXrefResolved(std::int32_t v) noexcept { xref_resolved_ = v; }
    [[nodiscard]] bool XrefDep() const noexcept { return xref_dep_; }
    void SetXrefDep(bool v) noexcept { xref_dep_ = v; }

    [[nodiscard]] std::int64_t XrefStartBit() const noexcept { return xref_start_bit_; }
    void SetXrefStartBit(std::int64_t v) noexcept { xref_start_bit_ = v; }
    [[nodiscard]] std::int64_t LightsAnchorBit() const noexcept { return lights_anchor_bit_; }
    void SetLightsAnchorBit(std::int64_t v) noexcept { lights_anchor_bit_ = v; }

    [[nodiscard]] std::uint64_t VisualStyleHandle() const noexcept {
        return visual_style_handle_;
    }
    void SetVisualStyleHandle(std::uint64_t v) noexcept { visual_style_handle_ = v; }

    [[nodiscard]] double ViewSize() const noexcept { return view_size_; }
    void SetViewSize(double v) noexcept { view_size_ = v; }
    [[nodiscard]] double ViewWidth() const noexcept { return view_width_; }
    void SetViewWidth(double v) noexcept { view_width_ = v; }
    [[nodiscard]] double AspectRatio() const noexcept { return aspect_ratio_; }
    void SetAspectRatio(double v) noexcept { aspect_ratio_ = v; }

    [[nodiscard]] double ViewCenterX() const noexcept { return view_center_x_; }
    [[nodiscard]] double ViewCenterY() const noexcept { return view_center_y_; }
    void SetViewCenter(double x, double y) noexcept {
        view_center_x_ = x;
        view_center_y_ = y;
    }

    [[nodiscard]] std::int64_t ViewSizeBit() const noexcept { return view_size_bit_; }
    [[nodiscard]] std::int64_t ViewWidthBit() const noexcept { return view_width_bit_; }
    [[nodiscard]] std::int64_t ViewCenterBit() const noexcept { return view_center_bit_; }
    void SetViewFitAnchors(std::int64_t size_bit, std::int64_t width_bit,
                           std::int64_t center_bit) noexcept {
        view_size_bit_ = size_bit;
        view_width_bit_ = width_bit;
        view_center_bit_ = center_bit;
    }
    [[nodiscard]] double ViewTwist() const noexcept { return view_twist_; }
    void SetViewTwist(double v) noexcept { view_twist_ = v; }
    [[nodiscard]] double LensLength() const noexcept { return lens_length_; }
    void SetLensLength(double v) noexcept { lens_length_ = v; }
    [[nodiscard]] double FrontClipZ() const noexcept { return front_clip_z_; }
    void SetFrontClipZ(double v) noexcept { front_clip_z_ = v; }
    [[nodiscard]] double BackClipZ() const noexcept { return back_clip_z_; }
    void SetBackClipZ(double v) noexcept { back_clip_z_ = v; }
    [[nodiscard]] std::int32_t ViewMode() const noexcept { return view_mode_; }
    void SetViewMode(std::int32_t v) noexcept { view_mode_ = v; }
    [[nodiscard]] std::int32_t RenderMode() const noexcept { return render_mode_; }
    void SetRenderMode(std::int32_t v) noexcept { render_mode_ = v; }
    [[nodiscard]] std::int32_t CircleZoom() const noexcept { return circle_zoom_; }
    void SetCircleZoom(std::int32_t v) noexcept { circle_zoom_ = v; }
    [[nodiscard]] std::int32_t GridFlags() const noexcept { return grid_flags_; }
    void SetGridFlags(std::int32_t v) noexcept { grid_flags_ = v; }
    [[nodiscard]] std::int32_t GridMajor() const noexcept { return grid_major_; }
    void SetGridMajor(std::int32_t v) noexcept { grid_major_ = v; }
    [[nodiscard]] bool HasR2007aFields() const noexcept { return has_r2007a_; }
    void SetHasR2007aFields(bool v) noexcept { has_r2007a_ = v; }

    [[nodiscard]] const VportAuxFields& AuxFields() const noexcept { return aux_fields_; }
    void SetAuxFields(VportAuxFields v) noexcept { aux_fields_ = std::move(v); }

    [[nodiscard]] bool Closed() const noexcept { return closed_; }
    void SetClosed(bool v) noexcept { closed_ = v; }

private:
    std::int16_t type_code_ = 0;
    std::string name_;
    bool xref_ref_ = false;
    std::int32_t xref_resolved_ = 0;
    bool xref_dep_ = false;
    std::int64_t xref_start_bit_ = -1;
    std::int64_t lights_anchor_bit_ = -1;
    std::uint64_t visual_style_handle_ = 0;
    double view_size_ = 0;
    double view_width_ = 0;
    double aspect_ratio_ = 0;
    double view_center_x_ = 0;
    double view_center_y_ = 0;
    std::int64_t view_size_bit_ = -1;
    std::int64_t view_width_bit_ = -1;
    std::int64_t view_center_bit_ = -1;
    double view_twist_ = 0;
    double lens_length_ = 0;
    double front_clip_z_ = 0;
    double back_clip_z_ = 0;
    std::int32_t view_mode_ = 0;
    std::int32_t render_mode_ = 0;
    std::int32_t circle_zoom_ = 0;
    std::int32_t grid_flags_ = 0;
    std::int32_t grid_major_ = 0;
    bool has_r2007a_ = false;
    VportAuxFields aux_fields_;
    bool closed_ = false;
};

class AppidRecordObject final : public Entity {
public:
    AppidRecordObject(std::uint64_t handle, std::int16_t type_code)
        : Entity(handle, EntityType::kAppidRecord), type_code_(type_code) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] std::int16_t DwgTypeCode() const noexcept { return type_code_; }

    [[nodiscard]] Box3 Bounds() const override { return Box3{}; }
    [[nodiscard]] bool HitTest(const Vec3& , double ) const override {
        return false;
    }
    EditStatus Translate(const Vec3& ) override {
        return EditStatus::Fail("APPID 表记录无几何可平移");
    }

    [[nodiscard]] const std::string& Name() const noexcept { return name_; }
    void SetName(std::string v) { name_ = std::move(v); }

    [[nodiscard]] std::uint8_t Flag() const noexcept { return flag_; }
    void SetFlag(std::uint8_t v) noexcept { flag_ = v; }

    [[nodiscard]] bool XrefRef() const noexcept { return xref_ref_; }
    void SetXrefRef(bool v) noexcept { xref_ref_ = v; }
    [[nodiscard]] std::int32_t XrefResolved() const noexcept { return xref_resolved_; }
    void SetXrefResolved(std::int32_t v) noexcept { xref_resolved_ = v; }
    [[nodiscard]] bool XrefDep() const noexcept { return xref_dep_; }
    void SetXrefDep(bool v) noexcept { xref_dep_ = v; }

    [[nodiscard]] bool Closed() const noexcept { return closed_; }
    void SetClosed(bool v) noexcept { closed_ = v; }

private:
    std::int16_t type_code_ = 0;
    std::string name_;
    std::uint8_t flag_ = 0;
    bool xref_ref_ = false;
    std::int32_t xref_resolved_ = 0;
    bool xref_dep_ = false;
    bool closed_ = false;
};

struct MLineStyleColor {
    std::int32_t index = 0;
    std::uint32_t rgb = 0;
    std::uint8_t flag = 0;
};

struct MLineStyleLine {
    double offset = 0;
    MLineStyleColor color;
    std::int32_t lt_index = -1;
    std::uint64_t lt_handle = 0;
};

class MLineStyleRecordObject final : public Entity {
public:
    MLineStyleRecordObject(std::uint64_t handle, std::int16_t type_code)
        : Entity(handle, EntityType::kMLineStyleRecord), type_code_(type_code) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] std::int16_t DwgTypeCode() const noexcept { return type_code_; }

    [[nodiscard]] Box3 Bounds() const override { return Box3{}; }
    [[nodiscard]] bool HitTest(const Vec3& , double ) const override {
        return false;
    }
    EditStatus Translate(const Vec3& ) override {
        return EditStatus::Fail("MLINESTYLE 记录无几何可平移");
    }

    [[nodiscard]] const std::string& Name() const noexcept { return name_; }
    void SetName(std::string v) { name_ = std::move(v); }

    [[nodiscard]] const std::string& Description() const noexcept { return description_; }
    void SetDescription(std::string v) { description_ = std::move(v); }

    [[nodiscard]] std::int32_t Flag() const noexcept { return flag_; }
    void SetFlag(std::int32_t v) noexcept { flag_ = v; }

    [[nodiscard]] const MLineStyleColor& FillColor() const noexcept { return fill_; }
    void SetFillColor(MLineStyleColor v) { fill_ = std::move(v); }

    [[nodiscard]] double StartAngle() const noexcept { return start_angle_; }
    void SetStartAngle(double v) noexcept { start_angle_ = v; }
    [[nodiscard]] double EndAngle() const noexcept { return end_angle_; }
    void SetEndAngle(double v) noexcept { end_angle_ = v; }

    [[nodiscard]] const std::vector<MLineStyleLine>& Lines() const noexcept { return lines_; }
    void SetLines(std::vector<MLineStyleLine> v) { lines_ = std::move(v); }

    [[nodiscard]] bool Closed() const noexcept { return closed_; }
    void SetClosed(bool v) noexcept { closed_ = v; }

private:
    std::int16_t type_code_ = 0;
    std::string name_;
    std::string description_;
    std::int32_t flag_ = 0;
    MLineStyleColor fill_;
    double start_angle_ = 0;
    double end_angle_ = 0;
    std::vector<MLineStyleLine> lines_;
    bool closed_ = false;
};

}
