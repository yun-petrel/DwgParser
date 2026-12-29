#include "edit_ops_apply_internal.hpp"

#include <utility>

#include "dwg/core/objects/edit_ops.hpp"
#include "dwg/core/version.hpp"

namespace dwg::api {

namespace {

std::string ToLower(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

std::string Hex64(std::uint64_t h) {
    static const char* kD = "0123456789ABCDEF";
    std::string s;
    do { s.insert(s.begin(), kD[h & 0xF]); h >>= 4; } while (h != 0);
    return s;
}

}

std::string ApplyBlockDefinitionOp(
    const core::objects::EditOp& op, core::DwgVersion version,
    const std::vector<core::objects::ObjectFrame>& frames,
    const BlockHeaderIndex& block_index, const std::set<std::string>& batch_names,
    const core::objects::FrameContext& ctx, std::uint64_t max_handle,
    const std::set<std::uint64_t>& used_new_handles, BlockDefApplyOutcome* out) {

    const std::string key = ToLower(op.block_name);
    for (const auto& [name, handle] : block_index.by_name) {
        if (ToLower(name) == key) {
            return "射程外：addBlockDefinition 的块名 '" + op.block_name +
                   "' 与本图既有块 h=0x" + Hex64(handle) + " 重名。";
        }
    }
    if (batch_names.count(key) != 0) {
        return "射程外：addBlockDefinition 的块名 '" + op.block_name +
               "' 与本单先前定义的块重名。";
    }

    const core::objects::ObjectFrame* control = nullptr;
    for (const auto& f : frames) {
        if (f.TypeCode() == 0x30) {
            control = &f;
            break;
        }
    }
    if (control == nullptr) {
        return std::string(
            "射程外：addBlockDefinition 不能落笔（本图无 BLOCK_CONTROL(0x30) 条目捕获面 "
            "⇒ 块头登记不进块表，造出来只会被整枚丢弃）。");
    }

    std::string why;
    auto built = core::objects::BuildBlockDefinitionFrames(
        version, max_handle + 1, op, control->Handle(), ctx, &why);
    if (!built) {
        return why.empty() ? std::string("addBlockDefinition 帧装配失败") : why;
    }

    for (const auto h : built->member_handles) {
        if (used_new_handles.count(h) != 0) {
            return std::string("落点句柄须为本图最大句柄之上的新句柄（尾接）");
        }
    }

    out->block_header_handle = built->block_header_handle;
    out->max_handle = built->member_handles.empty()
                          ? built->block_end_handle
                          : built->member_handles.back();
    out->control_handle = control->Handle();
    out->control_entry = built->block_header_handle;

    const std::size_t member_count = built->member_handles.size();
    out->added.push_back({built->block_header_handle, 0x31, std::move(built->frames[0])});
    out->added.push_back({built->block_begin_handle, 0x04, std::move(built->frames[1])});
    out->added.push_back({built->block_end_handle, 0x05,
                          std::move(built->frames[2 + member_count])});
    for (std::size_t i = 0; i < member_count; ++i) {
        out->added.push_back({built->member_handles[i], built->member_type_codes[i],
                              std::move(built->frames[2 + i])});
    }
    return "";
}

}
