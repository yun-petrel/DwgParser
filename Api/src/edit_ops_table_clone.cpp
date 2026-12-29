#include "edit_ops_table_clone.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/document.hpp"
#include "dwg/core/model/entities/symbol_tables.hpp"
#include "dwg/core/model/entities/table.hpp"
#include "dwg/core/objects/object_frame_rekey.hpp"
#include "dwg/core/objects/object_walker.hpp"
#include "edit_ops_table_shared.hpp"
#include "edit_ops_transplant.hpp"

namespace dwg::api::edit_ops_detail {
namespace {

namespace core = dwg::core;
namespace objects = dwg::core::objects;

using core::DwgVersion;

const core::BlockHeaderObject* FindBlockHeader(const core::Document& doc,
                                               std::uint64_t handle) {
    for (const auto& t : doc.TableObjects()) {
        if (const auto* bh = dynamic_cast<const core::BlockHeaderObject*>(t.get())) {
            if (bh->HandleId() == handle) return bh;
        }
    }
    return nullptr;
}

const core::objects::ObjectFrame* FindFrame(
    const std::vector<core::objects::ObjectFrame>& frames, std::uint64_t handle) {
    for (const auto& f : frames)
        if (f.Handle() == handle) return &f;
    return nullptr;
}

}

std::string PlanTableClone(
    const core::Document& host_doc, const std::vector<std::uint8_t>& objects,
    const std::vector<core::objects::ObjectFrame>& frames, DwgVersion version,
    const EditOp& op, std::uint64_t alloc_base,
    const std::set<std::uint64_t>& value_edit_handles,
    const std::set<std::uint64_t>& pending_delete,
    const std::set<std::uint64_t>& layer_edit_handles,
    const std::set<std::uint64_t>& already_transplanted, TableClonePlan* plan) {

    if (op.target == 0) return "射程外：addTableClone 未给源表句柄（handle）。";
    if (version == DwgVersion::kAc1015)
        return "射程外：R2000（AC1015）的 addTableClone 腿未移植（owned 向量/宿主挂接"
               "均无 R2000 骨架）；现服务 R2004 家族与 AC1021。";

    TableTriple src{};
    const core::Table* src_table = nullptr;
    if (std::string why =
            ResolveTriple(host_doc, op.target, "源", std::nullopt, &src, &src_table);
        !why.empty())
        return why;

    const auto& link = src_table->Companion();
    if (!link.bound)
        return "射程外：源 h=" + Hex(op.target) + " 伴生链未闭合（" + link.fail_reason +
               "）⇒ 克隆整链没有可复制的骨架，宁不造。";
    const std::uint64_t src_xdic = src_table->XdicHandle();
    if (src_xdic == 0)
        return "射程外：源 h=" + Hex(op.target) +
               " 的 xdic 字典解不出 ⇒ 531/532 的 owner 没有骨架，宁不造。";

    const std::uint64_t src_block = src_table->BlockHeaderHandle();
    if (src_block == 0)
        return "射程外：源 h=" + Hex(op.target) +
               " 的 *T 显示块句柄为空 ⇒ 显示块身份不可定，宁不造。";
    const core::BlockHeaderObject* src_block_obj = FindBlockHeader(host_doc, src_block);
    if (src_block_obj == nullptr)
        return "射程外：源 h=" + Hex(op.target) + " 的 *T 显示块（实体面 " + Hex(src_block) +
               "）不在本图块头表里。";
    const std::vector<std::uint64_t>& owned = src_block_obj->OwnedHandles();
    if (src_block_obj->NumOwned() < 0 || owned.empty())
        return "射程外：源 *T 显示块 h=" + Hex(src_block) +
               " 的 owned 成员向量未解出或为空 ⇒ 块成员无法枚举，克隆不完整，宁不造。";

    const core::objects::ObjectFrame* control_frame = nullptr;
    for (const auto& f : frames) {
        if (f.TypeCode() == 0x30) {
            control_frame = &f;
            break;
        }
    }
    if (control_frame == nullptr)
        return "射程外：本图无 BLOCK_CONTROL(0x30) 条目捕获面 ⇒ 新 *T 块头登记不进块表，"
               "造出来只会被外部读者整块丢弃，宁不造。";

    std::vector<std::uint64_t> src_set{src.table,        src.content, src.geometry,
                                       src_xdic,         link.xrecord_handle, src_block};
    for (const std::uint64_t h : owned)
        if (h != 0) src_set.push_back(h);
    {
        std::set<std::uint64_t> seen;
        for (const std::uint64_t h : src_set) {
            if (!seen.insert(h).second)
                return "射程外：源链句柄集有重复（成员向量与三面/伴面交叠）⇒ 映射不成双射，"
                       "宁不造。";
        }
    }

    for (const std::uint64_t h : src_set) {
        if (value_edit_handles.count(h) != 0)
            return "射程外：h=" + Hex(h) + " 本单已登记值级刀（值级改写与克隆逐帧互斥）"
                   "⇒ 请分两单。";
        if (pending_delete.count(h) != 0)
            return "射程外：h=" + Hex(h) + " 本单已登记 delete ⇒ 克隆已死的源没有意义。";
        if (layer_edit_handles.count(h) != 0)
            return "射程外：h=" + Hex(h) + " 本单已登记层刀（与克隆逐帧互斥）⇒ 请分两单。";
        if (already_transplanted.count(h) != 0)
            return "射程外：h=" + Hex(h) + " 本单已登记一枚整帧移植（克隆源不得是被移植面）"
                   "⇒ 请分两单。";
    }

    std::uint64_t tree_max = 0;
    for (const auto& f : frames) tree_max = std::max(tree_max, f.Handle());
    const std::uint64_t base = std::max(tree_max, alloc_base) + 1;
    std::uint64_t src_min = src_set[0];
    for (const std::uint64_t h : src_set) src_min = std::min(src_min, h);
    const std::uint64_t delta = base - src_min;
    objects::HandleRekeyMap map;
    for (const std::uint64_t h : src_set) map.emplace(h, h + delta);

    std::map<std::uint64_t, std::vector<std::uint8_t>> src_frames;
    for (const std::uint64_t h : src_set) {
        const auto* f = FindFrame(frames, h);
        if (f == nullptr)
            return "射程外：源链 h=" + Hex(h) + " 没切到帧 ⇒ 本手前提失效（切帧与走查不一致）。";
        src_frames.emplace(h, std::vector<std::uint8_t>(
                                  objects.begin() + static_cast<std::ptrdiff_t>(f->MsStart()),
                                  objects.begin() + static_cast<std::ptrdiff_t>(f->BodyEnd()) + 2));
    }

    for (const std::uint64_t h : src_set) {
        std::vector<objects::FrameRefRecord> refs;
        std::string why;
        if (!objects::TryListFrameRefs(src_frames[h], version, &refs, &why))
            return "射程外：源帧 h=" + Hex(h) + " 的句柄流解不闭合（" + why +
                   "）⇒ 无法预演平移，拒。";
        for (const auto& r : refs) {
            if (r.resolved == 0 || map.count(r.resolved) != 0) continue;
            if (IsRelativeCode(r.code))
                return "射程外：源帧 h=" + Hex(h) + " 有链外相对码引用（code=" +
                       std::to_string(r.code) + " → " + Hex(r.resolved) +
                       "）⇒ Δ 平移下该引用的语义会漂到不存在的对象，宁不造。";
        }
    }

    std::map<std::uint64_t, std::vector<std::uint8_t>> moved;
    for (const auto& [src_h, dst_h] : map) {
        std::vector<std::uint8_t> rekeyed;
        int touched = 0;
        std::string why;
        if (!objects::TryRekeyFrame(src_frames[src_h], version, map, false,
                                    &rekeyed, &touched, &why) &&
            !objects::TryRelayoutFrame(src_frames[src_h], version, map, false,
                                       nullptr, &rekeyed, &touched, &why)) {
            return "射程外：预演重键放弃（源 h=" + Hex(src_h) + " → 新 h=" + Hex(dst_h) +
                   "）：" + why + " ⇒ 宁不带源句柄出图。";
        }

        std::vector<objects::FrameRefRecord> before;
        std::vector<objects::FrameRefRecord> after;
        if (!objects::TryListFrameRefs(src_frames[src_h], version, &before, &why))
            return "自检不合：源帧 h=" + Hex(src_h) + " 的句柄流解不闭合（" + why + "）⇒ 拒。";
        if (!objects::TryListFrameRefs(rekeyed, version, &after, &why))
            return "自检不合：重键后 h=" + Hex(dst_h) + " 的句柄流解不闭合（" + why +
                   "）⇒ 拒。";
        if (before.size() != after.size())
            return "自检不合：h=" + Hex(dst_h) + " 重键前后引用枚数 " +
                   std::to_string(before.size()) + " → " + std::to_string(after.size()) +
                   " 不同，拒。";
        for (std::size_t i = 0; i < before.size(); ++i) {
            const auto mit = map.find(before[i].resolved);
            const std::uint64_t want = mit != map.end() ? mit->second : before[i].resolved;
            if (after[i].resolved != want)
                return "自检不合：h=" + Hex(dst_h) + " 第 " + std::to_string(i + 1) +
                       " 枚引用（code=" + std::to_string(before[i].code) + "）平移后解作 " +
                       Hex(after[i].resolved) + "、期望 " + Hex(want) +
                       " ⇒ 帧内引用没有整体平移，拒。";
        }
        std::uint64_t own = 0;
        if (!objects::TryReadFrameOwnHandle(rekeyed, version, &own, &why))
            return "自检不合：h=" + Hex(dst_h) + " 帧内自句柄读不出（" + why + "）⇒ 拒。";
        if (own != dst_h)
            return "自检不合：h=" + Hex(dst_h) + " 帧内自句柄读作 " + Hex(own) +
                   " ≠ 映射句柄（源句柄 " + Hex(src_h) + " 没重键）⇒ 拒。";
        moved.emplace(dst_h, std::move(rekeyed));
    }

    const std::uint64_t host_handle = src_table->OwnerHandle();
    if (host_handle == 0)
        return "射程外：源 h=" + Hex(op.target) +
               " 的宿主块头解不出（owner=0）⇒ 新表无处挂接，宁不造。";
    if (std::find(src_set.begin(), src_set.end(), host_handle) != src_set.end())
        return "射程外：宿主块头 h=" + Hex(host_handle) + " 与源链交叠 ⇒ 挂接自指，宁不造。";
    const core::BlockHeaderObject* host_obj = FindBlockHeader(host_doc, host_handle);
    if (host_obj == nullptr)
        return "射程外：源表宿主 h=" + Hex(host_handle) +
               " 不是 BLOCK_HEADER ⇒ 挂接无据，宁不造。";
    if (host_obj->NumOwned() < 0)
        return "射程外：宿主块头 h=" + Hex(host_handle) +
               " 的 owned 向量未解出 ⇒ 新表挂不进去（ODA 另存会把新表丢空），宁不造。";
    const core::objects::ObjectFrame* host_frame = FindFrame(frames, host_handle);
    if (host_frame == nullptr)
        return "射程外：宿主块头 h=" + Hex(host_handle) +
               " 没切到帧 ⇒ 本手前提失效（切帧与走查不一致）。";

    TableClonePlan out;
    out.host_handle = host_handle;
    {
        std::string why;
        auto host_patched = objects::PatchBlockHeaderAttachOwned(
            objects, *host_frame, version, map[src.table], &why);
        if (!host_patched.has_value()) {
            return "射程外：宿主挂接放弃（宿主 h=" + Hex(host_handle) + "）：" + why +
                   " ⇒ ODA 另存会把新表丢空，宁不造。";
        }
        out.host_frame = std::move(*host_patched);
    }
    out.control_handle = control_frame->Handle();

    {
        std::string why;
        auto patched = objects::PatchBlockControlAddEntry(objects, *control_frame, version,
                                                          map[src_block], &why);
        if (!patched.has_value()) return "射程外：块表登记放弃：" + why;
        out.control_frame = std::move(*patched);
    }

    for (const auto& [src_h, dst_h] : map) {
        const auto* f = FindFrame(frames, src_h);
        out.added.push_back({dst_h, f->TypeCode(), std::move(moved[dst_h])});
    }
    out.new_table = map[src.table];
    out.src_block = src_block;
    out.new_block = map[src_block];
    out.member_count = owned.size();
    const int rows = src_table->Rows();
    const int cols = src_table->Columns();
    out.faces = {
        {map[src.table], src.table, rows, cols, true},
        {map[src.content], src.content, rows, cols, false},
        {map[src.geometry], src.geometry, rows, cols, false},
    };
    *plan = std::move(out);
    return {};
}

std::string PlanTableClones(
    const core::Document& host_doc, const std::vector<std::uint8_t>& objects,
    const std::vector<core::objects::ObjectFrame>& frames, core::DwgVersion version,
    const std::vector<EditOp>& ops, const std::set<std::uint64_t>& value_edit_handles,
    const std::set<std::uint64_t>& pending_delete,
    const std::set<std::uint64_t>& layer_edit_handles,
    const std::vector<TransplantFace>& transplant_faces,
    std::vector<OpOutcome>* outcomes,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* host_frames,
    std::set<std::uint64_t>* aux_handles,
    std::vector<core::objects::EditOpsReport::Added>* added,
    std::vector<std::pair<std::uint64_t, std::vector<std::uint8_t>>>* control_patches,
    std::set<std::uint64_t>* used_new_handles, std::uint64_t* max_handle,
    std::vector<TableClonePlan>* plans) {
    std::set<std::uint64_t> already;
    for (const auto& f : transplant_faces) already.insert(f.dst);
    for (std::size_t i = 0; i < ops.size(); ++i) {
        if (ops[i].kind != EditOp::Kind::kAddTableClone) continue;
        if ((*outcomes)[i].status != OpOutcome::Status::kApplied) continue;
        TableClonePlan plan;
        const std::string why =
            PlanTableClone(host_doc, objects, frames, version, ops[i], *max_handle,
                           value_edit_handles, pending_delete, layer_edit_handles, already,
                           &plan);
        if (!why.empty()) {
            auto& o = (*outcomes)[i];
            o.status = OpOutcome::Status::kRejected;
            o.applied = false;
            o.handle = ops[i].target;
            o.reason = why;
            continue;
        }
        for (const auto& f : plan.faces) already.insert(f.dst);
        for (auto& a : plan.added) {
            if (a.handle != plan.new_table) aux_handles->insert(a.handle);
            used_new_handles->insert(a.handle);
            *max_handle = std::max(*max_handle, a.handle);
            added->push_back(std::move(a));
        }
        host_frames->emplace(plan.host_handle, std::move(plan.host_frame));

        control_patches->emplace_back(plan.control_handle, std::move(plan.control_frame));
        (*outcomes)[i].handle = plan.new_table;
        plans->push_back(std::move(plan));
    }
    for (const auto& o : *outcomes) {
        if (o.status == OpOutcome::Status::kRejected) {
            return "操作单被拒（第 " + std::to_string(o.index + 1) + " 枚 " + o.op_name +
                   "：" + o.reason + "）；整单未落盘";
        }
    }
    return {};
}

std::string VerifyCloneProduct(const core::Document& product_doc,
                               const TableClonePlan& plan) {
    std::vector<std::string> miss;
    std::set<std::uint64_t> face_handles;
    for (const auto& f : plan.faces) face_handles.insert(f.dst);
    for (const auto& face : plan.faces) {

        if (face.is_table) {
            const core::Table* table = FindTable(product_doc, face.dst);
            if (table == nullptr) {
                miss.push_back("h=" + Hex(face.dst) + " 产物回读不到克隆 530 表实体");
            } else {
                if (table->Rows() != face.rows || table->Columns() != face.cols)
                    miss.push_back("h=" + Hex(face.dst) + " 产物 " +
                                   std::to_string(table->Rows()) + "×" +
                                   std::to_string(table->Columns()) + " ≠ 登记 " +
                                   std::to_string(face.rows) + "×" +
                                   std::to_string(face.cols));

                const auto& link = table->Companion();
                if (!link.bound) {
                    miss.push_back("h=" + Hex(face.dst) + " 产物伴生链未闭合（" +
                                   link.fail_reason + "）");
                } else if (face_handles.count(link.content_handle) == 0 ||
                           face_handles.count(link.geometry_handle) == 0) {
                    miss.push_back("h=" + Hex(face.dst) + " 产物伴生面 " +
                                   Hex(link.content_handle) + "/" + Hex(link.geometry_handle) +
                                   " 不在本单克隆面里 ⇒ 531/532 认领关系断了");
                }

                if (plan.new_block != 0 && table->BlockHeaderHandle() != plan.new_block)
                    miss.push_back("h=" + Hex(face.dst) + " 产物 *T 显示块指 " +
                                   Hex(table->BlockHeaderHandle()) + " ≠ 新块头 " +
                                   Hex(plan.new_block));
            }
        } else {
            int r = 0;
            int c = 0;
            if (!CompanionGrid(product_doc, face.dst, &r, &c)) {
                miss.push_back("h=" + Hex(face.dst) + " 产物回读不到克隆伴生面记录");
            } else if (r != face.rows || c != face.cols) {
                miss.push_back("h=" + Hex(face.dst) + " 产物 " + std::to_string(r) + "×" +
                               std::to_string(c) + " ≠ 登记 " + std::to_string(face.rows) +
                               "×" + std::to_string(face.cols));
            }
        }

        if (face.donor != 0) {
            int r = 0;
            int c = 0;
            const bool present = FindTable(product_doc, face.donor) != nullptr ||
                                 CompanionGrid(product_doc, face.donor, &r, &c);
            if (!present)
                miss.push_back("源句柄 " + Hex(face.donor) +
                               " 在产物里消失 ⇒ 克隆不应摘源");
        }
    }

    if (plan.host_handle != 0 && plan.new_table != 0) {
        const core::BlockHeaderObject* host = FindBlockHeader(product_doc, plan.host_handle);
        if (host == nullptr) {
            miss.push_back("宿主块头 h=" + Hex(plan.host_handle) + " 在产物里消失");
        } else {
            const auto& owned = host->OwnedHandles();
            if (std::find(owned.begin(), owned.end(), plan.new_table) == owned.end())
                miss.push_back("宿主块头 h=" + Hex(plan.host_handle) +
                               " 的 owned 向量未认领新表 h=" + Hex(plan.new_table) +
                               " ⇒ ODA 按块头重建会丢空");
        }
    }

    if (plan.new_block != 0) {
        const core::BlockHeaderObject* nb = FindBlockHeader(product_doc, plan.new_block);
        if (nb == nullptr) {
            miss.push_back("新 *T 块头 h=" + Hex(plan.new_block) + " 不在产物块头表里");
        } else if (plan.member_count != 0 &&
                   static_cast<std::size_t>(nb->NumOwned()) != plan.member_count) {
            miss.push_back("新 *T 块头 h=" + Hex(plan.new_block) + " owned 成员 " +
                           std::to_string(nb->NumOwned()) + " ≠ 源 " +
                           std::to_string(plan.member_count));
        }
    }
    if (miss.empty()) return {};
    std::string s = "自证不合：产物回读 ";
    for (std::size_t i = 0; i < miss.size(); ++i) {
        if (i != 0) s += "；";
        s += miss[i];
    }
    return s + "。";
}

bool RejectR2000TableCloneIfNeeded(bool has_table_clone, core::DwgVersion version,
                                   const std::vector<EditOp>& ops,
                                   std::vector<OpOutcome>* outcomes, std::string* failure) {
    if (!has_table_clone || version != core::DwgVersion::kAc1015) return false;
    const std::string clone_why =
        "R2000（AC1015）的 addTableClone 腿未移植（R2000 块头无 owned 向量/宿主挂接"
        "骨架）；现服务 R2004 家族与 AC1021";
    for (std::size_t i = 0; i < ops.size(); ++i) {
        if (ops[i].kind != EditOp::Kind::kAddTableClone) continue;
        auto& o = (*outcomes)[i];
        o.status = OpOutcome::Status::kRejected;
        o.applied = false;
        o.handle = ops[i].target;
        o.reason = clone_why;
    }
    if (failure != nullptr) {
        *failure = "操作单被拒（addTableClone：" + clone_why + "）；整单未落盘";
    }
    return true;
}

}
