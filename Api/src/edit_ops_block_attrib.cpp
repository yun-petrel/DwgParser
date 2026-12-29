#include "edit_ops_apply_internal.hpp"

#include <utility>

#include "dwg/core/version.hpp"

namespace dwg::api {

std::string ApplyBlockReferenceAttribs(
    core::DwgVersion version, const core::objects::EditOp& op,
    const core::objects::FrameContext& ctx, std::uint64_t max_handle,
    const std::set<std::uint64_t>& used_new_handles, BlockAttribApplyOutcome* out) {
    const std::size_t n = op.attribs.size();
    if (n == 0) return std::string("射程外：attributes 为空（不带属性走既有老路）");

    if (op.at_handle != 0 && op.at_handle <= max_handle) {
        return std::string("落点句柄须为本图最大句柄之上的新句柄（尾接）");
    }
    const std::uint64_t insert_h = op.at_handle != 0 ? op.at_handle : max_handle + 1;
    const std::uint64_t first_attrib = insert_h + 1;
    const std::uint64_t seq_h = insert_h + n + 1;

    if (used_new_handles.count(insert_h) != 0 ||
        used_new_handles.count(seq_h) != 0) {
        return std::string("落点句柄须为本图最大句柄之上的新句柄（尾接）");
    }
    for (std::size_t k = 0; k < n; ++k) {
        if (used_new_handles.count(first_attrib + k) != 0) {
            return std::string("落点句柄须为本图最大句柄之上的新句柄（尾接）");
        }
    }

    core::objects::FrameContext ins_ctx = ctx;
    ins_ctx.insert_attrib_handles.reserve(n);
    for (std::size_t k = 0; k < n; ++k) {
        ins_ctx.insert_attrib_handles.push_back(first_attrib + k);
    }
    ins_ctx.insert_seqend_handle = seq_h;
    std::string why;
    auto ins_frame =
        core::objects::BuildEntityFrame(version, insert_h, kTypeInsert, op, ins_ctx, &why);
    if (!ins_frame) return why.empty() ? std::string("INSERT 帧发射失败") : why;

    std::vector<core::objects::EditOpsReport::Added> added;
    added.reserve(2 + n);
    added.push_back({insert_h, kTypeInsert, std::move(*ins_frame)});

    for (std::size_t k = 0; k < n; ++k) {
        core::objects::EditOp a = op;
        a.text = op.attribs[k].value;
        a.tag = op.attribs[k].tag;
        a.x1 = op.attribs[k].x;
        a.y1 = op.attribs[k].y;
        a.height = op.attribs[k].height;
        a.rotation = op.attribs[k].rotation;
        a.halign = op.attribs[k].halign;
        a.valign = op.attribs[k].valign;

        a.width_factor = op.attribs[k].width_factor;
        const bool align_slot =
            op.attribs[k].halign != 0 || op.attribs[k].valign != 0;
        a.has_align = align_slot;
        if (align_slot) {
            a.align_x = op.attribs[k].align_x;
            a.align_y = op.attribs[k].align_y;
        }
        a.attrib_flags = op.attribs[k].flags;
        a.attrib_lock_position = op.attribs[k].lock_position;
        core::objects::FrameContext attr_ctx = ctx;
        attr_ctx.entmode = 0;
        attr_ctx.owner_handle = insert_h;
        attr_ctx.color = 256;
        auto fr = core::objects::BuildEntityFrame(version, first_attrib + k, kTypeAttrib,
                                                  a, attr_ctx, &why);
        if (!fr) return why.empty() ? std::string("ATTRIB 帧发射失败") : why;
        added.push_back({first_attrib + k, kTypeAttrib, std::move(*fr)});
    }

    {
        core::objects::EditOp s = op;
        core::objects::FrameContext seq_ctx = ctx;
        seq_ctx.entmode = 0;
        seq_ctx.owner_handle = insert_h;
        seq_ctx.color = 256;
        auto fr = core::objects::BuildEntityFrame(version, seq_h, kTypeSeqEnd, s, seq_ctx, &why);
        if (!fr) return why.empty() ? std::string("SEQEND 帧发射失败") : why;
        added.push_back({seq_h, kTypeSeqEnd, std::move(*fr)});
    }

    out->insert_handle = insert_h;
    out->max_handle = seq_h;
    out->added = std::move(added);
    return "";
}

}
