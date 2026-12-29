#include "edit_ops_apply_internal.hpp"

#include <algorithm>
#include <map>
#include <utility>

#include "dwg/core/document.hpp"
#include "dwg/core/model/entities/symbol_tables.hpp"
#include "dwg/core/objects/dimension_geometry_codec.hpp"
#include "dwg/core/objects/object_frame.hpp"
#include "write_export_internal.hpp"

namespace dwg::api {
namespace {

constexpr std::int16_t kTypeBlockHeader = 0x31;
constexpr std::int16_t kTypeBlockBegin = 0x04;
constexpr std::int16_t kTypeEndBlk = 0x05;

std::int16_t DimBlockItemCode(const core::objects::DimBlockItem& item) {
    switch (item.type) {
        case core::objects::DimBlockItem::Type::kLine: return kTypeLine;
        case core::objects::DimBlockItem::Type::kSolid: return kTypeSolid;
        case core::objects::DimBlockItem::Type::kText: return kTypeMText;
    }
    return 0;
}

}

DimHostAnchors ResolveDimHostAnchors(const core::Document& doc) {
    DimHostAnchors anchors;
    for (const auto& t : doc.TableObjects()) {
        if (const auto* ar = dynamic_cast<const core::AppidRecordObject*>(t.get());
            ar != nullptr && ar->Name() == "ACAD") {
            anchors.acad_appid_handle = ar->HandleId();
            break;
        }
    }
    for (const auto& t : doc.TableObjects()) {
        if (const auto* sc = dynamic_cast<const core::SymbolTableControlObject*>(t.get());
            sc != nullptr && sc->Kind() == core::SymbolTableKind::kBlock) {
            anchors.block_control_handle = sc->HandleId();
            break;
        }
    }
    return anchors;
}

bool TryEmitDimensionBlock(
    core::DwgVersion version, const core::objects::EditOp& op, std::int16_t type_code,
    std::uint64_t dim_handle, const core::objects::FrameContext& frame_ctx,
    const DimHostAnchors& anchors, std::span<const std::uint8_t> objects,
    const std::vector<core::objects::ObjectFrame>& frames, std::uint64_t* max_handle,
    std::set<std::uint64_t>* used_new_handles,
    std::vector<core::objects::EditOpsReport::Added>* added,
    std::set<std::uint64_t>* block_frame_handles,
    std::map<std::uint64_t, std::vector<std::uint64_t>>* control_entries,
    std::string* why) {
    const auto fail = [why](std::string message) {
        if (why != nullptr) *why = std::move(message);
        return false;
    };

    if (op.dim_block_items.empty() || version != core::DwgVersion::kAc1018 ||
        (type_code != 0x15 && type_code != 0x16 && type_code != 0x18 &&
         type_code != 0x19 && type_code != 0x1A)) {
        return fail("射程外：匿名 *D 块只随标注族（linear/aligned/angular/radius/"
                    "diameter）的 AC1018 目标发射");
    }

    const std::uint64_t btr = *max_handle + 1;
    const std::uint64_t beg = *max_handle + 2;
    const std::uint64_t end_blk = *max_handle + 3;
    const std::uint64_t first_content = *max_handle + 4;
    std::string block_why;
    auto block_frames = core::objects::BuildDimBlockFrames(
        version, btr, beg, end_blk, first_content, op.dim_block_items, frame_ctx,
        anchors.block_control_handle, &block_why);
    if (!block_frames) return fail("造块失败：" + block_why);

    core::objects::FrameContext dim_ctx = frame_ctx;
    dim_ctx.dimblock_handle = btr;
    std::string dim_why;
    auto dim_frame =
        core::objects::BuildEntityFrame(version, dim_handle, type_code, op, dim_ctx, &dim_why);
    if (!dim_frame) return fail("带块标注帧重发失败：" + dim_why);

    const auto ctrl = std::find_if(frames.begin(), frames.end(),
                                   [](const core::objects::ObjectFrame& f) {
                                       return f.TypeCode() == 0x30;
                                   });
    if (ctrl == frames.end()) return fail("图内无 BLOCK_CONTROL(0x30) 帧");
    std::string ctrl_why;
    auto& pending = (*control_entries)[ctrl->Handle()];
    pending.push_back(btr);
    if (!core::objects::PatchBlockControlAddEntries(objects, ctrl->MsStart(), version,
                                                    pending, &ctrl_why)) {
        pending.pop_back();
        return fail("BLOCK_CONTROL 条目扩容失败：" + ctrl_why);
    }

    added->back().frame = std::move(*dim_frame);
    added->push_back({btr, kTypeBlockHeader, std::move((*block_frames)[0])});
    added->push_back({beg, kTypeBlockBegin, std::move((*block_frames)[1])});
    added->push_back({end_blk, kTypeEndBlk, std::move((*block_frames)[2])});
    for (std::size_t k = 3; k < block_frames->size(); ++k) {
        added->push_back({first_content + (k - 3),
                          DimBlockItemCode(op.dim_block_items[k - 3]),
                          std::move((*block_frames)[k])});
    }
    for (std::uint64_t bh = btr; bh < first_content + op.dim_block_items.size(); ++bh) {
        used_new_handles->insert(bh);
        block_frame_handles->insert(bh);
    }
    *max_handle = first_content + op.dim_block_items.size() - 1;
    return true;
}

std::string MergeBlockControlEntries(
    const std::map<std::uint64_t, std::vector<std::uint64_t>>& control_entries,
    std::span<const std::uint8_t> objects, core::DwgVersion version,
    const std::map<std::uint64_t, std::size_t>& frame_by_handle,
    const std::vector<core::objects::ObjectFrame>& frames,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* value_frames,
    std::vector<ValueShift>* value_shifts) {
    for (const auto& [handle, entries] : control_entries) {
        const auto fit = frame_by_handle.find(handle);
        if (fit == frame_by_handle.end()) {
            return "BLOCK_CONTROL 句柄 0x" + Hex64(handle) +
                   " 不在本图对象流（走查与登记面不一致）";
        }
        const auto& f = frames[fit->second];
        std::string why;
        std::optional<std::vector<std::uint8_t>> patched;
        if (version == core::DwgVersion::kAc1018) {

            patched = core::objects::PatchBlockControlAddEntries(objects, f.MsStart(),
                                                                  version, entries, &why);
        } else {

            const std::vector<std::uint8_t> obj_vec(objects.begin(), objects.end());
            patched = core::objects::PatchBlockControlAddEntries(obj_vec, f, version,
                                                                  entries, &why);
        }
        if (!patched) return "BLOCK_CONTROL 条目扩容失败：" + why;
        const std::uint64_t old_end = static_cast<std::uint64_t>(f.BodyEnd()) + 2;
        value_shifts->push_back(
            {old_end,
             static_cast<std::int64_t>(patched->size()) -
                 static_cast<std::int64_t>(old_end - f.MsStart())});
        (*value_frames)[handle] = std::move(*patched);
    }
    return "";
}

std::string MergeBlockControlPatches(
    std::vector<std::pair<std::uint64_t, std::vector<std::uint8_t>>>* patches,
    const std::map<std::uint64_t, std::size_t>& frame_by_handle,
    const std::vector<core::objects::ObjectFrame>& frames,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* value_frames,
    std::vector<ValueShift>* value_shifts) {
    for (auto& [handle, bytes] : *patches) {
        const auto fit = frame_by_handle.find(handle);
        if (fit == frame_by_handle.end()) {
            return "BLOCK_CONTROL 句柄 0x" + Hex64(handle) +
                   " 不在本图对象流（走查与登记面不一致）";
        }
        const auto& f = frames[fit->second];
        const std::uint64_t old_end = static_cast<std::uint64_t>(f.BodyEnd()) + 2;
        value_shifts->push_back(
            {old_end, static_cast<std::int64_t>(bytes.size()) -
                          static_cast<std::int64_t>(old_end - f.MsStart())});
        (*value_frames)[handle] = std::move(bytes);
    }
    patches->clear();
    return "";
}

}
