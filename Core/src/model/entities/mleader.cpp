#include "dwg/core/model/entities/mleader.hpp"

#include <cmath>
#include <iomanip>
#include <sstream>

#include "dwg/core/edit/edit_types.hpp"
#include "dwg/core/model/geometry.hpp"

namespace dwg::core {
namespace {

double PointSegmentDistance3d(const Vec3& p, const Vec3& a, const Vec3& b) {
    const double abx = b.x - a.x;
    const double aby = b.y - a.y;
    const double abz = b.z - a.z;
    const double apx = p.x - a.x;
    const double apy = p.y - a.y;
    const double apz = p.z - a.z;
    const double len2 = abx * abx + aby * aby + abz * abz;
    double t = 0.0;
    if (len2 > 0.0) {
        t = (apx * abx + apy * aby + apz * abz) / len2;
        if (t < 0.0) t = 0.0;
        else if (t > 1.0) t = 1.0;
    }
    const double dx = apx - abx * t;
    const double dy = apy - aby * t;
    const double dz = apz - abz * t;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

}

std::vector<Vec2> MLeader::LeaderPoints() const {
    std::vector<Vec2> pts;
    for (const auto& node : leaders_) {
        for (const auto& line : node.lines) {
            for (const auto& p : line.points) pts.push_back(p.Xy());
        }
    }
    return pts;
}

std::string MLeader::ContentType() const noexcept {
    if (has_text_content_) return "MText";
    if (has_block_content_) return "Block";
    return "None";
}

Box3 MLeader::Bounds() const {

    Box3 box;
    for (const auto& node : leaders_) {
        box.Add(node.last_leader_line_point);
        for (const auto& line : node.lines) {
            for (const auto& p : line.points) box.Add(p);
        }
    }
    return box;
}

bool MLeader::HitTest(const Vec3& point, double tolerance) const {

    if (!(tolerance >= 0.0) || !std::isfinite(tolerance)) return false;

    for (const auto& node : leaders_) {
        for (const auto& line : node.lines) {
            if (line.points.empty()) continue;
            if (line.points.size() == 1) {
                const double dx = point.x - line.points[0].x;
                const double dy = point.y - line.points[0].y;
                const double dz = point.z - line.points[0].z;
                if (std::sqrt(dx * dx + dy * dy + dz * dz) <= tolerance) return true;
                continue;
            }
            for (std::size_t i = 0; i + 1 < line.points.size(); ++i) {
                if (PointSegmentDistance3d(point, line.points[i], line.points[i + 1]) <= tolerance)
                    return true;
            }
        }
    }
    return false;
}

EditStatus MLeader::Translate(const Vec3& delta) {

    for (auto& node : leaders_) {
        node.last_leader_line_point.x += delta.x;
        node.last_leader_line_point.y += delta.y;
        node.last_leader_line_point.z += delta.z;
        for (auto& line : node.lines) {
            for (auto& p : line.points) {
                p.x += delta.x;
                p.y += delta.y;
                p.z += delta.z;
            }
        }
    }
    content_base_.x += delta.x;
    content_base_.y += delta.y;
    content_base_.z += delta.z;
    content_location_.x += delta.x;
    content_location_.y += delta.y;
    content_location_.z += delta.z;
    context_block_location_.x += delta.x;
    context_block_location_.y += delta.y;
    context_block_location_.z += delta.z;
    base_.x += delta.x;
    base_.y += delta.y;
    base_.z += delta.z;
    MarkModelEdited();
    return EditStatus::Success();
}

std::string MLeader::Describe() const {
    std::size_t vertex_count = 0;
    for (const auto& node : leaders_) {
        for (const auto& line : node.lines) vertex_count += line.points.size();
    }
    std::ostringstream os;
    os << "MLeader h=0x" << std::hex << std::uppercase << HandleId() << std::dec << " "
       << leaders_.size() << " 引线 " << vertex_count << " 折点";
    if (has_text_content_) os << " 文本=\"" << content_text_ << '"';
    return os.str();
}

EditStatus MLeader::Apply(const edit::EditCommand& command) {

    using K = edit::EditCommandKind;
    if (command.kind == K::kSetText) {
        if (command.key == "mleaderContentText") {
            SetContentText(command.text);
            if (!command.text.empty()) SetHasTextContent(true);
            MarkModelEdited();
            return EditStatus::Success();
        }
        return Entity::Apply(command);
    }
    if (command.kind != K::kSetScalar) return Entity::Apply(command);
    const double v = command.scalar;
    if (!std::isfinite(v)) return EditStatus::Fail("多重引线属性值必须为有限数");
    const auto flag = [&v](bool& out) -> bool {
        if (v != 0.0 && v != 1.0) return false;
        out = v != 0.0;
        return true;
    };
    if (command.key == "mleaderScale") {
        if (!(v > 0.0)) return EditStatus::Fail("全局比例必须为正");
        SetContextScale(v);
    } else if (command.key == "mleaderArrowSize") {
        if (v < 0.0) return EditStatus::Fail("箭头大小不能为负");
        SetCtxArrowSize(v);
    } else if (command.key == "mleaderDoglegLength") {
        if (v < 0.0) return EditStatus::Fail("基线距离不能为负");
        SetDoglegLength(v);
    } else if (command.key == "mleaderLandingGap") {
        if (v < 0.0) return EditStatus::Fail("基线间隙不能为负");
        SetLandingGap(v);
    } else if (command.key == "mleaderTextHeight") {
        if (!(v > 0.0)) return EditStatus::Fail("文字高度必须为正");
        SetMTextHeight(v);
    } else if (command.key == "mleaderContentWidth") {
        if (v < 0.0) return EditStatus::Fail("文字宽度不能为负");
        SetContentWidth(v);
    } else if (command.key == "mleaderMTextLineSpacingFactor") {
        if (!(v > 0.0)) return EditStatus::Fail("行距比例必须为正");
        SetMTextLineSpacingFactor(v);
    } else if (command.key == "mleaderMTextLineSpacingStyle") {
        const int s = static_cast<int>(std::lround(v));
        if (std::fabs(v - s) > 1e-9 || (s != 1 && s != 2))
            return EditStatus::Fail("行距样式仅支持 1(至少)/2(固定)");
        SetMTextLineSpacingStyle(static_cast<std::int64_t>(s));
    } else if (command.key == "mleaderTypeBs") {
        const int t = static_cast<int>(std::lround(v));
        if (std::fabs(v - t) > 1e-9 || t < 0 || t > 3)
            return EditStatus::Fail("引线类型仅支持 0(无)/1(直线)/2(折线)/3(样条)");
        SetTypeBS(static_cast<std::int64_t>(t));
    } else if (command.key == "mleaderHasLanding") {
        bool b = false;
        if (!flag(b)) return EditStatus::Fail("水平基线仅接受 0/1");
        SetHasLanding(b);
    } else if (command.key == "mleaderIsTextExtended") {
        bool b = false;
        if (!flag(b)) return EditStatus::Fail("引线延伸仅接受 0/1");
        SetIsTextExtended(b);
    } else if (command.key == "mleaderIsBgFill") {
        bool b = false;
        if (!flag(b)) return EditStatus::Fail("背景遮罩仅接受 0/1");
        SetMTextIsBgFill(b);
    } else if (command.key == "mleaderAnnotative" ||
               command.key == "mleaderIsAnnotative") {

        bool b = false;
        if (!flag(b)) return EditStatus::Fail("注释性仅接受 0/1");
        SetIsAnnotative(b);
    } else if (command.key == "mleaderHasTextFrame") {

        bool b = false;
        if (!flag(b)) return EditStatus::Fail("文字加框仅接受 0/1");
        SetHasTextFrame(b);
    } else if (command.key == "mleaderContentRotation") {

        SetContentRotation(v);
    } else if (command.key == "mleaderDirection") {

        const int d = static_cast<int>(std::lround(v));
        if (std::fabs(v - d) > 1e-9 || d < 0 || d > 2)
            return EditStatus::Fail("方向仅支持 0(水平)/1(随样式)/2(始终向右)");
        SetTextAngleType(static_cast<std::int64_t>(d));
    } else if (command.key == "mleaderStyleAttachment") {

        const int a = static_cast<int>(std::lround(v));
        if (std::fabs(v - a) > 1e-9 || (a != 0 && a != 1))
            return EditStatus::Fail("连接类型仅支持 0(水平)/1(垂直)");
        SetStyleAttachment(static_cast<std::int64_t>(a));
    } else if (command.key == "mleaderAlign") {

        const int a = static_cast<int>(std::lround(v));
        if (std::fabs(v - a) > 1e-9 || a < 1 || a > 3)
            return EditStatus::Fail("对正仅支持 1(左)/2(中)/3(右)");
        SetMTextAlignment(static_cast<std::int64_t>(a));
    } else if (command.key == "mleaderLineWeight") {

        const int lw = static_cast<int>(std::lround(v));
        if (std::fabs(v - lw) > 1e-9 || lw < -3 || lw > 211)
            return EditStatus::Fail("引线线宽仅支持 -3(Default)/-2(ByBlock)/-1(ByLayer) 或 0..211");
        SetTopLineWeight(static_cast<std::int64_t>(lw));
    } else if (command.key == "mleaderLineColor") {

        const int aci = static_cast<int>(std::lround(v));
        if (std::fabs(v - aci) > 1e-9 || aci < 0 || aci > 256)
            return EditStatus::Fail("引线颜色仅支持 0(ByBlock)/1..255(ACI)/256(ByLayer)");
        MLeaderColor c;
        c.index = static_cast<std::int16_t>(aci);
        SetTopLineColor(c);
    } else if (command.key == "mleaderLineType") {

        if (v < 0.0 || v > 9007199254740992.0 || std::trunc(v) != v)
            return EditStatus::Fail("引线线型仅支持非负整数句柄");
        SetLineLtypeHandle(static_cast<EntityHandle>(v));
    } else if (command.key == "mleaderContentStyleName") {

        if (v < 0.0 || v > 9007199254740992.0 || std::trunc(v) != v)
            return EditStatus::Fail("文字样式仅支持非负整数句柄");
        SetContentStyleHandle(static_cast<EntityHandle>(v));
    } else if (command.key == "mleaderStyleName") {

        if (v < 0.0 || v > 9007199254740992.0 || std::trunc(v) != v)
            return EditStatus::Fail("多重引线样式仅支持非负整数句柄");
        SetMLeaderStyleHandle(static_cast<EntityHandle>(v));
    } else if (command.key == "mleaderArrowType") {

        if (v < 0.0 || v > 9007199254740992.0 || std::trunc(v) != v)
            return EditStatus::Fail("箭头类型仅支持非负整数句柄");
        SetArrowHandle(static_cast<EntityHandle>(v));
    } else if (command.key == "mleaderAttachTop" ||
               command.key == "mleaderAttachBottom") {

        const int a = static_cast<int>(std::lround(v));
        if (std::fabs(v - a) > 1e-9 || a < 0 || a > 8)
            return EditStatus::Fail("连接位置仅支持 0..8（第一行顶部..所有文字加下划线）");
        if (command.key == "mleaderAttachTop")
            SetTextLeft(static_cast<std::int64_t>(a));
        else
            SetTextRight(static_cast<std::int64_t>(a));
    } else {
        return Entity::Apply(command);
    }
    MarkModelEdited();
    return EditStatus::Success();
}

std::vector<edit::PropertyRow> MLeader::CustomProperties() const {

    std::size_t vertex_count = 0;
    for (const auto& node : leaders_) {
        for (const auto& line : node.lines) vertex_count += line.points.size();
    }
    const auto i64 = [](std::int64_t v) { return std::to_string(v); };
    const auto line_color_index = [this]() -> std::int64_t {
        if (!top_line_color_.has_value()) return 256;
        const int idx = top_line_color_->index;
        return (idx >= 0 && idx <= 256) ? idx : 256;
    }();
    return {
        {"引线", "mleaderLeaderCount", i64(static_cast<std::int64_t>(leaders_.size())), true},
        {"引线", "mleaderVertexCount", i64(static_cast<std::int64_t>(vertex_count)), true},
        {"引线", "mleaderDoglegLength", edit::FormatNumber(dogleg_length_), true},
        {"引线", "mleaderLandingGap", edit::FormatNumber(landing_gap_), true},
        {"引线", "mleaderHasLanding", has_landing_ ? "1" : "0", true},
        {"文字", "mleaderMTextLineSpacingFactor",
         edit::FormatNumber(mtext_line_spacing_factor_), true},
        {"文字", "mleaderMTextLineSpacingStyle", i64(mtext_line_spacing_style_), true},
        {"文字", "mleaderIsTextExtended", is_text_extended_ ? "1" : "0", true},
        {"文字", "mleaderIsBgFill", mtext_is_bg_fill_ ? "1" : "0", true},
        {"内容", "mleaderHasContent",
         has_text_content_ || has_block_content_ ? "true" : "false", true},
        {"内容", "mleaderContentType", ContentType(), true},
        {"内容", "mleaderContentText", content_text_, true},
        {"内容", "mleaderContentWidth", edit::FormatNumber(content_width_), true},
        {"内容", "mleaderContentHeight", edit::FormatNumber(content_height_), true},
        {"内容", "mleaderTextHeight", edit::FormatNumber(mtext_height_), true},
        {"通用", "mleaderScale", edit::FormatNumber(context_scale_), true},
        {"通用", "mleaderArrowSize", edit::FormatNumber(ctx_arrow_size_), true},
        {"通用", "mleaderScaleFactor", edit::FormatNumber(scale_factor_), true},
        {"通用", "mleaderClassVersion", i64(class_version_), true},
        {"通用", "mleaderCaptured", captured_ ? "true" : "false", true},
        {"通用", "mleaderOverrideFlags", i64(override_flags_), true},
        {"通用", "mleaderTypeBs", i64(type_bs_), true},
        {"通用", "mleaderStyleAttachment", i64(style_attachment_), false},
        {"通用", "mleaderIsAnnotative", is_annotative_ ? "1" : "0", false},

        {"通用", "mleaderAnnotative", is_annotative_ ? "1" : "0", false},
        {"通用", "mleaderHasTextFrame", has_text_frame_ ? "1" : "0", false},
        {"通用", "mleaderIpeAlignment", i64(ipe_alignment_), true},
        {"通用", "mleaderJustification", i64(justification_), true},
        {"通用", "mleaderNormalReversed", is_normal_reversed_ ? "true" : "false", true},
        {"通用", "mleaderNegTextDir", is_neg_text_dir_ ? "true" : "false", true},
        {"通用", "mleaderBlockRotation", edit::FormatNumber(block_rotation_), true},
        {"通用", "mleaderContentRotation", edit::FormatNumber(content_rotation_), false},
        {"文字", "mleaderDirection", i64(text_angle_type_), false},
        {"通用", "mleaderTopLineWeight", i64(top_line_weight_), false},

        {"通用", "mleaderLineWeight", i64(top_line_weight_), false},

        {"引线", "mleaderLineColor", i64(line_color_index), false},

        {"引线", "mleaderLineType",
         std::to_string(static_cast<unsigned long long>(line_ltype_handle_)), false},

        {"文字", "mleaderContentStyleName",
         std::to_string(static_cast<unsigned long long>(content_style_handle_)), false},

        {"通用", "mleaderStyleName",
         std::to_string(static_cast<unsigned long long>(mleader_style_handle_)), false},

        {"引线", "mleaderArrowType",
         std::to_string(static_cast<unsigned long long>(arrow_handle_)), false},
        {"文字", "mleaderAlign", i64(mtext_alignment_), false},

        {"文字", "mleaderAttachTop", i64(text_left_), false},
        {"文字", "mleaderAttachBottom", i64(text_right_), false},
    };
}

std::vector<Grip> MLeader::Grips() const {

    std::vector<Grip> grips;
    grips.push_back(Grip{0, content_base_, "contentBase"});
    std::uint32_t idx = 1;
    for (std::size_t n = 0; n < leaders_.size(); ++n) {
        const auto& node = leaders_[n];
        if (!node.has_last_leader_line_point) continue;
        grips.push_back(Grip{idx++, node.last_leader_line_point,
                             "leader[" + std::to_string(n) + "].last"});
    }
    return grips;
}

EditStatus MLeader::MoveGrip(std::uint32_t index, const Vec3& to) {
    if (index == 0) {
        SetContentBase(to);
        MarkModelEdited();
        return EditStatus::Success();
    }

    std::uint32_t idx = 1;
    for (auto& node : leaders_) {
        if (!node.has_last_leader_line_point) continue;
        if (idx == index) {
            node.last_leader_line_point = to;
            MarkModelEdited();
            return EditStatus::Success();
        }
        ++idx;
    }
    return EditStatus::Fail("MULTILEADER 把子序号越界（共 " + std::to_string(Grips().size()) +
                            " 枚）");
}

EditStatus MLeader::Transform(const Matrix2d& m) {

    SetContentBase(m.Apply(content_base_));
    for (auto& node : leaders_) {
        node.last_leader_line_point = m.Apply(node.last_leader_line_point);
        node.dogleg_vector = m.ApplyVector(node.dogleg_vector);
        for (auto& line : node.lines) {
            for (auto& p : line.points) p = m.Apply(p);
        }
    }

    const double scale = m.AverageScale();
    if (scale > 0.0) {
        SetMTextHeight(mtext_height_ * scale);
        SetCtxArrowSize(ctx_arrow_size_ * scale);
        SetLandingGap(landing_gap_ * scale);
        if (dogleg_length_ > 0.0) SetDoglegLength(dogleg_length_ * scale);
    }
    return EditStatus::Success();
}

}
