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
#include <vector>

#include "dwg/core/model/entity.hpp"
#include "dwg/core/model/entity_visitor.hpp"

namespace dwg::core {

struct MLeaderColor {
    std::int16_t index = 0;
    std::uint32_t rgb = 0;
    std::string name;
    std::string book_name;
};

struct MLeaderLine {

    std::vector<Vec3> points;

    std::int64_t line_index = 0;

    std::int64_t type = 0;
    std::int64_t line_weight = 0;
    double arrow_size = 0.0;
    bool has_arrow_size = false;
    std::int64_t flags = 0;
    std::optional<MLeaderColor> color;

    EntityHandle ltype_handle = 0;

    EntityHandle arrow_handle = 0;
};

struct MLeaderNode {
    bool has_last_leader_line_point = false;
    bool has_dogleg = false;
    Vec3 last_leader_line_point{};
    Vec3 dogleg_vector{};
    std::int64_t branch_index = 0;
    double dogleg_length = 0.0;
    std::int64_t attach_dir = 0;
    std::vector<MLeaderLine> lines;
};

struct MLeaderBlockLabel {
    std::string text;
    std::int64_t ui_index = 0;
    double width = 0.0;
};

class MLeader final : public Entity {
public:
    explicit MLeader(EntityHandle handle = 0) noexcept
        : Entity(handle, EntityType::kMLeader) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] std::int64_t ClassVersion() const noexcept { return class_version_; }
    void SetClassVersion(std::int64_t v) noexcept { class_version_ = v; }

    [[nodiscard]] bool Captured() const noexcept { return captured_; }
    void SetCaptured(bool v) noexcept { captured_ = v; }
    [[nodiscard]] bool IsR2013Plus() const noexcept { return is_r2013_plus_; }
    void SetIsR2013Plus(bool v) noexcept { is_r2013_plus_ = v; }

    [[nodiscard]] std::uint64_t XdicHandle() const noexcept { return xdic_handle_; }
    void SetXdicHandle(std::uint64_t v) noexcept { xdic_handle_ = v; }

    [[nodiscard]] const std::vector<MLeaderNode>& Leaders() const noexcept { return leaders_; }
    std::vector<MLeaderNode>& MutableLeaders() { return leaders_; }
    [[nodiscard]] std::size_t LeaderCount() const noexcept { return leaders_.size(); }

    [[nodiscard]] std::vector<Vec2> LeaderPoints() const;

    [[nodiscard]] double ContextScale() const noexcept { return context_scale_; }
    void SetContextScale(double v) noexcept { context_scale_ = v; }
    [[nodiscard]] Vec3 ContentBase() const noexcept { return content_base_; }
    void SetContentBase(const Vec3& v) noexcept { content_base_ = v; }
    [[nodiscard]] double MTextHeight() const noexcept { return mtext_height_; }
    void SetMTextHeight(double v) noexcept { mtext_height_ = v; }
    [[nodiscard]] double CtxArrowSize() const noexcept { return ctx_arrow_size_; }
    void SetCtxArrowSize(double v) noexcept { ctx_arrow_size_ = v; }
    [[nodiscard]] double LandingGap() const noexcept { return landing_gap_; }
    void SetLandingGap(double v) noexcept { landing_gap_ = v; }
    [[nodiscard]] std::int64_t CtxTextLeft() const noexcept { return ctx_text_left_; }
    void SetCtxTextLeft(std::int64_t v) noexcept { ctx_text_left_ = v; }
    [[nodiscard]] std::int64_t CtxTextRight() const noexcept { return ctx_text_right_; }
    void SetCtxTextRight(std::int64_t v) noexcept { ctx_text_right_ = v; }
    [[nodiscard]] std::int64_t CtxTextAngleType() const noexcept { return ctx_text_angle_type_; }
    void SetCtxTextAngleType(std::int64_t v) noexcept { ctx_text_angle_type_ = v; }
    [[nodiscard]] std::int64_t CtxTextAlignment() const noexcept { return ctx_text_alignment_; }
    void SetCtxTextAlignment(std::int64_t v) noexcept { ctx_text_alignment_ = v; }

    [[nodiscard]] std::int64_t CtxTextTop() const noexcept { return ctx_text_top_; }
    void SetCtxTextTop(std::int64_t v) noexcept { ctx_text_top_ = v; }
    [[nodiscard]] std::int64_t CtxTextBottom() const noexcept { return ctx_text_bottom_; }
    void SetCtxTextBottom(std::int64_t v) noexcept { ctx_text_bottom_ = v; }

    [[nodiscard]] bool HasTextContent() const noexcept { return has_text_content_; }
    void SetHasTextContent(bool v) noexcept { has_text_content_ = v; }
    [[nodiscard]] bool HasBlockContent() const noexcept { return has_block_content_; }
    void SetHasBlockContent(bool v) noexcept { has_block_content_ = v; }

    [[nodiscard]] std::string ContentType() const noexcept;
    [[nodiscard]] const std::string& ContentText() const noexcept { return content_text_; }
    void SetContentText(std::string v) { content_text_ = std::move(v); }
    [[nodiscard]] Vec3 ContentNormal() const noexcept { return content_normal_; }
    void SetContentNormal(const Vec3& v) noexcept { content_normal_ = v; }
    [[nodiscard]] Vec3 ContentLocation() const noexcept { return content_location_; }
    void SetContentLocation(const Vec3& v) noexcept { content_location_ = v; }
    [[nodiscard]] Vec3 ContentDirection() const noexcept { return content_direction_; }
    void SetContentDirection(const Vec3& v) noexcept { content_direction_ = v; }
    [[nodiscard]] double ContentRotation() const noexcept { return content_rotation_; }
    void SetContentRotation(double v) noexcept { content_rotation_ = v; }
    [[nodiscard]] double ContentWidth() const noexcept { return content_width_; }
    void SetContentWidth(double v) noexcept { content_width_ = v; }
    [[nodiscard]] double ContentHeight() const noexcept { return content_height_; }
    void SetContentHeight(double v) noexcept { content_height_ = v; }

    [[nodiscard]] double MTextLineSpacingFactor() const noexcept { return mtext_line_spacing_factor_; }
    void SetMTextLineSpacingFactor(double v) noexcept { mtext_line_spacing_factor_ = v; }
    [[nodiscard]] std::int64_t MTextLineSpacingStyle() const noexcept { return mtext_line_spacing_style_; }
    void SetMTextLineSpacingStyle(std::int64_t v) noexcept { mtext_line_spacing_style_ = v; }
    [[nodiscard]] std::int64_t MTextAlignment() const noexcept { return mtext_alignment_; }
    void SetMTextAlignment(std::int64_t v) noexcept { mtext_alignment_ = v; }
    [[nodiscard]] std::int64_t MTextFlow() const noexcept { return mtext_flow_; }
    void SetMTextFlow(std::int64_t v) noexcept { mtext_flow_ = v; }
    [[nodiscard]] double MTextBgScale() const noexcept { return mtext_bg_scale_; }
    void SetMTextBgScale(double v) noexcept { mtext_bg_scale_ = v; }
    [[nodiscard]] std::int64_t MTextBgTransparency() const noexcept { return mtext_bg_transparency_; }
    void SetMTextBgTransparency(std::int64_t v) noexcept { mtext_bg_transparency_ = v; }
    [[nodiscard]] bool MTextIsBgFill() const noexcept { return mtext_is_bg_fill_; }
    void SetMTextIsBgFill(bool v) noexcept { mtext_is_bg_fill_ = v; }
    [[nodiscard]] bool MTextIsBgMaskFill() const noexcept { return mtext_is_bg_mask_fill_; }
    void SetMTextIsBgMaskFill(bool v) noexcept { mtext_is_bg_mask_fill_ = v; }
    [[nodiscard]] std::int64_t MTextColType() const noexcept { return mtext_col_type_; }
    void SetMTextColType(std::int64_t v) noexcept { mtext_col_type_ = v; }
    [[nodiscard]] bool MTextIsHeightAuto() const noexcept { return mtext_is_height_auto_; }
    void SetMTextIsHeightAuto(bool v) noexcept { mtext_is_height_auto_ = v; }
    [[nodiscard]] double MTextColWidth() const noexcept { return mtext_col_width_; }
    void SetMTextColWidth(double v) noexcept { mtext_col_width_ = v; }
    [[nodiscard]] double MTextColGutter() const noexcept { return mtext_col_gutter_; }
    void SetMTextColGutter(double v) noexcept { mtext_col_gutter_ = v; }
    [[nodiscard]] bool MTextIsColFlowReversed() const noexcept { return mtext_is_col_flow_reversed_; }
    void SetMTextIsColFlowReversed(bool v) noexcept { mtext_is_col_flow_reversed_ = v; }
    [[nodiscard]] bool MTextWordBreak() const noexcept { return mtext_word_break_; }
    void SetMTextWordBreak(bool v) noexcept { mtext_word_break_ = v; }

    [[nodiscard]] bool MTextUnknownTailBit() const noexcept { return mtext_unknown_tail_bit_; }
    void SetMTextUnknownTailBit(bool v) noexcept { mtext_unknown_tail_bit_ = v; }
    [[nodiscard]] const std::vector<double>& MTextColSizes() const noexcept { return mtext_col_sizes_; }
    std::vector<double>& MutableMTextColSizes() { return mtext_col_sizes_; }
    [[nodiscard]] bool IsNormalReversed() const noexcept { return is_normal_reversed_; }
    void SetIsNormalReversed(bool v) noexcept { is_normal_reversed_ = v; }

    [[nodiscard]] const std::optional<MLeaderColor>& ContextTextColor() const noexcept { return context_text_color_; }
    void SetContextTextColor(std::optional<MLeaderColor> v) noexcept { context_text_color_ = std::move(v); }
    [[nodiscard]] const std::optional<MLeaderColor>& ContextBackgroundColor() const noexcept { return context_background_color_; }
    void SetContextBackgroundColor(std::optional<MLeaderColor> v) noexcept { context_background_color_ = std::move(v); }
    [[nodiscard]] const std::optional<MLeaderColor>& ContextBlockColor() const noexcept { return context_block_color_; }
    void SetContextBlockColor(std::optional<MLeaderColor> v) noexcept { context_block_color_ = std::move(v); }

    [[nodiscard]] Vec3 ContextBlockNormal() const noexcept { return context_block_normal_; }
    void SetContextBlockNormal(const Vec3& v) noexcept { context_block_normal_ = v; }
    [[nodiscard]] Vec3 ContextBlockLocation() const noexcept { return context_block_location_; }
    void SetContextBlockLocation(const Vec3& v) noexcept { context_block_location_ = v; }
    [[nodiscard]] Vec3 ContextBlockScale() const noexcept { return context_block_scale_; }
    void SetContextBlockScale(const Vec3& v) noexcept { context_block_scale_ = v; }
    [[nodiscard]] double ContextBlockRotation() const noexcept { return context_block_rotation_; }
    void SetContextBlockRotation(double v) noexcept { context_block_rotation_ = v; }
    [[nodiscard]] const std::vector<double>& ContextBlockTransform() const noexcept { return context_block_transform_; }
    std::vector<double>& MutableContextBlockTransform() { return context_block_transform_; }

    [[nodiscard]] Vec3 Base() const noexcept { return base_; }
    void SetBase(const Vec3& v) noexcept { base_ = v; }
    [[nodiscard]] Vec3 BaseDir() const noexcept { return base_dir_; }
    void SetBaseDir(const Vec3& v) noexcept { base_dir_ = v; }
    [[nodiscard]] Vec3 BaseVert() const noexcept { return base_vert_; }
    void SetBaseVert(const Vec3& v) noexcept { base_vert_ = v; }

    [[nodiscard]] std::int64_t OverrideFlags() const noexcept { return override_flags_; }
    void SetOverrideFlags(std::int64_t v) noexcept { override_flags_ = v; }
    [[nodiscard]] std::int64_t TypeBS() const noexcept { return type_bs_; }
    void SetTypeBS(std::int64_t v) noexcept { type_bs_ = v; }
    [[nodiscard]] const std::optional<MLeaderColor>& TopLineColor() const noexcept { return top_line_color_; }
    void SetTopLineColor(std::optional<MLeaderColor> v) noexcept { top_line_color_ = std::move(v); }
    [[nodiscard]] std::int64_t TopLineWeight() const noexcept { return top_line_weight_; }
    void SetTopLineWeight(std::int64_t v) noexcept { top_line_weight_ = v; }
    [[nodiscard]] bool HasLanding() const noexcept { return has_landing_; }
    void SetHasLanding(bool v) noexcept { has_landing_ = v; }
    [[nodiscard]] bool HasDogleg() const noexcept { return has_dogleg_; }
    void SetHasDogleg(bool v) noexcept { has_dogleg_ = v; }
    [[nodiscard]] double DoglegLength() const noexcept { return dogleg_length_; }
    void SetDoglegLength(double v) noexcept { dogleg_length_ = v; }
    [[nodiscard]] double TopArrowSize() const noexcept { return top_arrow_size_; }
    void SetTopArrowSize(double v) noexcept { top_arrow_size_ = v; }
    [[nodiscard]] std::int64_t StyleContent() const noexcept { return style_content_; }
    void SetStyleContent(std::int64_t v) noexcept { style_content_ = v; }
    [[nodiscard]] std::int64_t TextLeft() const noexcept { return text_left_; }
    void SetTextLeft(std::int64_t v) noexcept { text_left_ = v; }
    [[nodiscard]] std::int64_t TextRight() const noexcept { return text_right_; }
    void SetTextRight(std::int64_t v) noexcept { text_right_ = v; }
    [[nodiscard]] std::int64_t TextAngleType() const noexcept { return text_angle_type_; }
    void SetTextAngleType(std::int64_t v) noexcept { text_angle_type_ = v; }
    [[nodiscard]] std::int64_t TextAlignment() const noexcept { return text_alignment_; }
    void SetTextAlignment(std::int64_t v) noexcept { text_alignment_ = v; }
    [[nodiscard]] const std::optional<MLeaderColor>& TopTextColor() const noexcept { return top_text_color_; }
    void SetTopTextColor(std::optional<MLeaderColor> v) noexcept { top_text_color_ = std::move(v); }
    [[nodiscard]] bool HasTextFrame() const noexcept { return has_text_frame_; }
    void SetHasTextFrame(bool v) noexcept { has_text_frame_ = v; }
    [[nodiscard]] const std::optional<MLeaderColor>& TopBlockColor() const noexcept { return top_block_color_; }
    void SetTopBlockColor(std::optional<MLeaderColor> v) noexcept { top_block_color_ = std::move(v); }
    [[nodiscard]] Vec3 BlockScale() const noexcept { return block_scale_; }
    void SetBlockScale(const Vec3& v) noexcept { block_scale_ = v; }
    [[nodiscard]] double BlockRotation() const noexcept { return block_rotation_; }
    void SetBlockRotation(double v) noexcept { block_rotation_ = v; }
    [[nodiscard]] std::int64_t StyleAttachment() const noexcept { return style_attachment_; }
    void SetStyleAttachment(std::int64_t v) noexcept { style_attachment_ = v; }
    [[nodiscard]] bool IsAnnotative() const noexcept { return is_annotative_; }
    void SetIsAnnotative(bool v) noexcept { is_annotative_ = v; }

    [[nodiscard]] EntityHandle StyleHandle() const noexcept { return style_handle_; }
    void SetStyleHandle(EntityHandle h) noexcept { style_handle_ = h; }

    [[nodiscard]] EntityHandle MLeaderStyleHandle() const noexcept { return mleader_style_handle_; }
    void SetMLeaderStyleHandle(EntityHandle h) noexcept { mleader_style_handle_ = h; }

    [[nodiscard]] EntityHandle ContentStyleHandle() const noexcept { return content_style_handle_; }
    void SetContentStyleHandle(EntityHandle h) noexcept { content_style_handle_ = h; }

    [[nodiscard]] EntityHandle LineLtypeHandle() const noexcept { return line_ltype_handle_; }
    void SetLineLtypeHandle(EntityHandle h) noexcept { line_ltype_handle_ = h; }

    [[nodiscard]] EntityHandle ArrowHandle() const noexcept { return arrow_handle_; }
    void SetArrowHandle(EntityHandle h) noexcept { arrow_handle_ = h; }

    [[nodiscard]] double ScaleFactor() const noexcept { return scale_factor_; }
    void SetScaleFactor(double v) noexcept { scale_factor_ = v; }
    [[nodiscard]] const std::vector<MLeaderBlockLabel>& BlockLabels() const noexcept { return block_labels_; }
    std::vector<MLeaderBlockLabel>& MutableBlockLabels() { return block_labels_; }
    [[nodiscard]] const std::vector<bool>& ArrowheadDefaults() const noexcept { return arrowhead_defaults_; }
    std::vector<bool>& MutableArrowheadDefaults() { return arrowhead_defaults_; }
    [[nodiscard]] std::int64_t IpeAlignment() const noexcept { return ipe_alignment_; }
    void SetIpeAlignment(std::int64_t v) noexcept { ipe_alignment_ = v; }
    [[nodiscard]] std::int64_t Justification() const noexcept { return justification_; }
    void SetJustification(std::int64_t v) noexcept { justification_ = v; }
    [[nodiscard]] bool IsNegTextDir() const noexcept { return is_neg_text_dir_; }
    void SetIsNegTextDir(bool v) noexcept { is_neg_text_dir_ = v; }

    [[nodiscard]] std::int64_t AttachDir() const noexcept { return attach_dir_; }
    void SetAttachDir(std::int64_t v) noexcept { attach_dir_ = v; }
    [[nodiscard]] std::int64_t AttachTop() const noexcept { return attach_top_; }
    void SetAttachTop(std::int64_t v) noexcept { attach_top_ = v; }
    [[nodiscard]] std::int64_t AttachBottom() const noexcept { return attach_bottom_; }
    void SetAttachBottom(std::int64_t v) noexcept { attach_bottom_ = v; }

    [[nodiscard]] bool IsTextExtended() const noexcept { return is_text_extended_; }
    void SetIsTextExtended(bool v) noexcept { is_text_extended_ = v; }

    [[nodiscard]] Box3 Bounds() const override;
    [[nodiscard]] bool HitTest(const Vec3& point, double tolerance) const override;
    [[nodiscard]] std::vector<Grip> Grips() const override;
    EditStatus MoveGrip(std::uint32_t index, const Vec3& to) override;
    EditStatus Translate(const Vec3& delta) override;
    EditStatus Transform(const Matrix2d& m) override;
    EditStatus Apply(const edit::EditCommand& command) override;
    [[nodiscard]] std::string Describe() const override;
    [[nodiscard]] std::vector<edit::PropertyRow> CustomProperties() const override;

private:
    bool captured_ = false;
    bool is_r2013_plus_ = false;
    std::uint64_t xdic_handle_ = 0;
    std::int64_t class_version_ = 0;
    std::vector<MLeaderNode> leaders_;

    double context_scale_ = 1.0;
    Vec3 content_base_{};
    double mtext_height_ = 0.0;
    double ctx_arrow_size_ = 0.0;
    double landing_gap_ = 0.0;
    std::int64_t ctx_text_left_ = 0;
    std::int64_t ctx_text_right_ = 0;
    std::int64_t ctx_text_angle_type_ = 0;
    std::int64_t ctx_text_alignment_ = 0;
    std::int64_t ctx_text_top_ = 0;
    std::int64_t ctx_text_bottom_ = 0;
    bool has_text_content_ = false;
    bool has_block_content_ = false;
    std::string content_text_;
    Vec3 content_normal_{};
    Vec3 content_location_{};
    Vec3 content_direction_{};
    double content_rotation_ = 0.0;
    double content_width_ = 0.0;
    double content_height_ = 0.0;
    double mtext_line_spacing_factor_ = 0.0;
    std::int64_t mtext_line_spacing_style_ = 0;
    std::int64_t mtext_alignment_ = 0;
    std::int64_t mtext_flow_ = 0;
    double mtext_bg_scale_ = 0.0;
    std::int64_t mtext_bg_transparency_ = 0;
    bool mtext_is_bg_fill_ = false;
    bool mtext_is_bg_mask_fill_ = false;
    std::int64_t mtext_col_type_ = 0;
    bool mtext_is_height_auto_ = false;
    double mtext_col_width_ = 0.0;
    double mtext_col_gutter_ = 0.0;
    bool mtext_is_col_flow_reversed_ = false;
    bool mtext_word_break_ = false;
    bool mtext_unknown_tail_bit_ = false;
    std::vector<double> mtext_col_sizes_;
    bool is_normal_reversed_ = false;
    std::optional<MLeaderColor> context_text_color_;
    std::optional<MLeaderColor> context_background_color_;
    std::optional<MLeaderColor> context_block_color_;
    Vec3 context_block_normal_{};
    Vec3 context_block_location_{};
    Vec3 context_block_scale_{1.0, 1.0, 1.0};
    double context_block_rotation_ = 0.0;
    std::vector<double> context_block_transform_;
    Vec3 base_{};
    Vec3 base_dir_{};
    Vec3 base_vert_{};

    std::int64_t override_flags_ = 0;
    std::int64_t type_bs_ = 0;
    std::optional<MLeaderColor> top_line_color_;
    std::int64_t top_line_weight_ = 0;
    bool has_landing_ = false;
    bool has_dogleg_ = false;
    double dogleg_length_ = 0.0;
    double top_arrow_size_ = 0.0;
    std::int64_t style_content_ = 0;
    std::int64_t text_left_ = 0;
    std::int64_t text_right_ = 0;
    std::int64_t text_angle_type_ = 0;
    std::int64_t text_alignment_ = 0;
    std::optional<MLeaderColor> top_text_color_;
    bool has_text_frame_ = false;
    std::optional<MLeaderColor> top_block_color_;
    Vec3 block_scale_{1.0, 1.0, 1.0};
    double block_rotation_ = 0.0;
    std::int64_t style_attachment_ = 0;
    bool is_annotative_ = false;

    double scale_factor_ = 1.0;
    std::vector<MLeaderBlockLabel> block_labels_;
    std::vector<bool> arrowhead_defaults_;
    std::int64_t ipe_alignment_ = 0;
    std::int64_t justification_ = 0;
    bool is_neg_text_dir_ = false;

    std::int64_t attach_dir_ = 0;
    std::int64_t attach_top_ = 0;
    std::int64_t attach_bottom_ = 0;
    bool is_text_extended_ = false;
    EntityHandle style_handle_ = 0;
    EntityHandle mleader_style_handle_ = 0;
    EntityHandle content_style_handle_ = 0;
    EntityHandle line_ltype_handle_ = 0;
    EntityHandle arrow_handle_ = 0;
};

}
