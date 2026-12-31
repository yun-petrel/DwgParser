#include "edit_ops_apply_internal.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "dwg/core/document.hpp"
#include "dwg/core/model/entities/insert.hpp"
#include "dwg/core/model/entities/symbol_tables.hpp"
#include "dwg/core/objects/edit_ops.hpp"
#include "dwg/core/objects/entity_attr_edit.hpp"
#include "dwg/core/objects/layer_add_frame.hpp"
#include "dwg/core/objects/layout_frame_codec.hpp"
#include "dwg/core/objects/object_frame.hpp"
#include "dwg/core/version.hpp"
#include "edit_ops_layers_internal.hpp"

namespace dwg::api {
namespace core = dwg::core;
namespace {

bool AsciiIEqual(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const unsigned char ca = static_cast<unsigned char>(a[i]);
        const unsigned char cb = static_cast<unsigned char>(b[i]);
        if (std::tolower(ca) != std::tolower(cb)) return false;
    }
    return true;
}

bool LookupNameCI(const std::map<std::string, std::uint64_t>& table, const std::string& name,
                  std::uint64_t* out) {
    const auto exact = table.find(name);
    if (exact != table.end()) {
        *out = exact->second;
        return true;
    }
    for (const auto& [key, value] : table) {
        if (AsciiIEqual(key, name)) {
            *out = value;
            return true;
        }
    }
    return false;
}

bool DecodeUtf8Cp(const std::string& s, std::size_t i, std::uint32_t* cp, std::size_t* len) {
    const auto b0 = static_cast<unsigned char>(s[i]);
    if (b0 < 0x80) { *cp = b0; *len = 1; return true; }
    const std::size_t n = s.size();
    if ((b0 & 0xE0) == 0xC0 && i + 1 < n) {
        const auto b1 = static_cast<unsigned char>(s[i + 1]);
        if ((b1 & 0xC0) != 0x80) return false;
        const std::uint32_t v = (static_cast<std::uint32_t>(b0 & 0x1F) << 6) | (b1 & 0x3F);
        if (v < 0x80) return false;
        *cp = v; *len = 2; return true;
    }
    if ((b0 & 0xF0) == 0xE0 && i + 2 < n) {
        const auto b1 = static_cast<unsigned char>(s[i + 1]);
        const auto b2 = static_cast<unsigned char>(s[i + 2]);
        if ((b1 & 0xC0) != 0x80 || (b2 & 0xC0) != 0x80) return false;
        const std::uint32_t v = (static_cast<std::uint32_t>(b0 & 0x0F) << 12) |
                                (static_cast<std::uint32_t>(b1 & 0x3F) << 6) | (b2 & 0x3F);
        if (v < 0x800 || (v >= 0xD800 && v <= 0xDFFF)) return false;
        *cp = v; *len = 3; return true;
    }
    if ((b0 & 0xF8) == 0xF0 && i + 3 < n) {
        const auto b1 = static_cast<unsigned char>(s[i + 1]);
        const auto b2 = static_cast<unsigned char>(s[i + 2]);
        const auto b3 = static_cast<unsigned char>(s[i + 3]);
        if ((b1 & 0xC0) != 0x80 || (b2 & 0xC0) != 0x80 || (b3 & 0xC0) != 0x80) return false;
        const std::uint32_t v = (static_cast<std::uint32_t>(b0 & 0x07) << 18) |
                                (static_cast<std::uint32_t>(b1 & 0x3F) << 12) |
                                (static_cast<std::uint32_t>(b2 & 0x3F) << 6) | (b3 & 0x3F);
        if (v < 0x10000 || v > 0x10FFFF) return false;
        *cp = v; *len = 4; return true;
    }
    return false;
}

bool ValidateLayerName(const std::string& name, std::string* why) {
    const auto fail = [why](std::string reason) {
        if (why != nullptr) *why = std::move(reason);
        return false;
    };
    if (name.empty()) return fail("新图层名不能为空");
    const auto is_ws = [](unsigned char c) {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
    };
    if (is_ws(static_cast<unsigned char>(name.front())) ||
        is_ws(static_cast<unsigned char>(name.back())))
        return fail("新图层名首尾不得有空白");
    static const char* kForbidden = "<>/\\\":;?*|,=`";
    std::size_t i = 0;
    std::size_t cps = 0;
    while (i < name.size()) {
        const auto b = static_cast<unsigned char>(name[i]);
        if (b < 0x20 || b == 0x7F)
            return fail("新图层名含控制字符（非法）");
        if (b < 0x80) {
            if (std::string(kForbidden).find(static_cast<char>(b)) != std::string::npos)
                return fail("新图层名含非法字符（< > / \\ \" : ; ? * | , = ` 不可用）");
            ++i;
            ++cps;
        } else {
            std::uint32_t cp = 0;
            std::size_t len = 0;
            if (!DecodeUtf8Cp(name, i, &cp, &len))
                return fail("新图层名不是合法 UTF-8");
            i += len;
            ++cps;
        }
        if (cps > 255) return fail("新图层名超过 255 码点上限");
    }
    return true;
}

}

std::string PlanLayerAdditions(
    const core::Document& host_doc, std::span<const std::uint8_t> objects,
    const std::vector<core::objects::ObjectFrame>& frames,
    const std::map<std::uint64_t, std::size_t>& frame_by_handle,
    core::DwgVersion version, const std::vector<EditOp>& ops,
    const std::map<std::string, std::uint64_t>& ltype_by_name,
    std::vector<OpOutcome>* outcomes,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* value_frames,
    std::vector<ValueShift>* value_shifts,
    std::vector<core::objects::EditOpsReport::Added>* added,
    std::set<std::uint64_t>* used_new_handles, std::uint64_t* max_handle,
    std::map<std::string, std::uint64_t>* layer_by_name,
    std::set<std::uint64_t>* layer_record_handles,
    std::set<std::uint64_t>* added_layer_handles) {
    if (outcomes == nullptr || max_handle == nullptr || added == nullptr)
        return "addLayer 内部错误：登记面缺席";
    const auto reject = [&](std::size_t i, std::uint64_t handle, std::string reason) {
        auto& o = (*outcomes)[i];
        o.status = OpOutcome::Status::kRejected;
        o.applied = false;
        o.handle = handle;
        o.reason = std::move(reason);
    };

    std::set<std::string> existing_names;
    for (const auto& t : host_doc.TableObjects()) {
        if (const auto* lr = dynamic_cast<const core::LayerRecordObject*>(t.get())) {
            std::string folded = lr->Name();
            for (auto& c : folded)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            existing_names.insert(std::move(folded));
        }
    }

    std::uint64_t control_handle = 0;
    for (const auto& t : host_doc.TableObjects()) {
        if (const auto* c = dynamic_cast<const core::SymbolTableControlObject*>(t.get());
            c != nullptr && c->Kind() == core::SymbolTableKind::kLayer) {
            control_handle = c->HandleId();
            break;
        }
    }
    const auto ctrl_fit = frame_by_handle.find(control_handle);
    std::size_t template_ms_start = 0;
    bool have_template = false;
    for (const auto& t : host_doc.TableObjects()) {
        if (dynamic_cast<const core::LayerRecordObject*>(t.get()) == nullptr) continue;
        const auto fit = frame_by_handle.find(t->HandleId());
        if (fit != frame_by_handle.end() && fit->second < frames.size()) {
            template_ms_start = frames[fit->second].MsStart();
            have_template = true;
            break;
        }
    }

    core::objects::LayerControlEntryDelta delta;
    for (std::size_t i = 0; i < ops.size(); ++i) {
        if (ops[i].kind != EditOp::Kind::kAddLayer) continue;
        const auto& op = ops[i];
        std::string why;
        if (!ValidateLayerName(op.layer_name, &why)) {
            reject(i, 0, why);
            continue;
        }
        std::string folded = op.layer_name;
        for (auto& c : folded)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (existing_names.count(folded) != 0) {
            reject(i, 0, "图层名「" + op.layer_name + "」已存在（同表大小写不敏感重名）");
            continue;
        }
        if (op.attr_color < 1 || op.attr_color > 255) {
            reject(i, 0, "addLayer 的 color 须为 1..255 的整数（ACI）");
            continue;
        }
        std::uint64_t ltype_handle = 0;
        if (!LookupNameCI(ltype_by_name, op.linetype_name, &ltype_handle) ||
            ltype_handle == 0) {
            reject(i, 0, "线型名「" + op.linetype_name + "」不在本图 LTYPE 表");
            continue;
        }
        if (control_handle == 0 || ctrl_fit == frame_by_handle.end()) {
            reject(i, 0, "图内无 LAYER_CONTROL(0x32) 条目捕获面，addLayer 不能落笔");
            continue;
        }
        if (!have_template) {
            reject(i, 0, "图内无既有 LAYER(0x33) 帧作形制模板，addLayer 不能落笔");
            continue;
        }
        const std::uint64_t handle = *max_handle + 1;
        auto built = core::objects::BuildLayerRecordFrame(
            version, handle, op.layer_name, op.attr_color, ltype_handle, control_handle,
            objects, template_ms_start, &why);
        if (!built) {
            reject(i, 0, why.empty() ? "LAYER 合成帧失败" : why);
            continue;
        }
        used_new_handles->insert(handle);
        *max_handle = handle;
        added->push_back({handle, 0x33, std::move(built->bytes)});
        delta.add.push_back(handle);
        existing_names.insert(folded);
        layer_by_name->emplace(op.layer_name, handle);
        layer_record_handles->insert(handle);
        if (added_layer_handles != nullptr) added_layer_handles->insert(handle);
        (*outcomes)[i].handle = handle;
    }
    if (delta.add.empty()) return {};

    const auto& ctrl_frame = frames[ctrl_fit->second];
    std::string patch_why;
    auto patched = core::objects::PatchLayerControlEntries(
        objects, ctrl_frame.MsStart(), version, delta, &patch_why);
    if (!patched) {
        for (std::size_t i = 0; i < ops.size(); ++i) {
            if (ops[i].kind == EditOp::Kind::kAddLayer &&
                (*outcomes)[i].status == OpOutcome::Status::kApplied) {
                reject(i, 0, "LAYER_CONTROL 条目扩容失败：" + patch_why);
            }
        }

        if (added_layer_handles != nullptr) {
            added->erase(std::remove_if(added->begin(), added->end(),
                                        [&](const core::objects::EditOpsReport::Added& a) {
                                            return added_layer_handles->count(a.handle) != 0;
                                        }),
                         added->end());
        }
        return {};
    }
    const std::uint64_t old_end = static_cast<std::uint64_t>(ctrl_frame.BodyEnd()) + 2;
    value_shifts->push_back(
        {old_end, static_cast<std::int64_t>(patched->size()) -
                      static_cast<std::int64_t>(old_end - ctrl_frame.MsStart())});
    (*value_frames)[control_handle] = std::move(*patched);
    return {};
}

std::string ApplyAddLayerRecordPatches(
    const std::map<std::uint64_t, std::vector<edit_ops_detail::LayerRecordOp>>& ops_by_handle,
    const std::map<std::uint64_t, std::vector<std::size_t>>& op_indices,
    core::DwgVersion version, const std::set<std::uint64_t>& added_layer_handles,
    std::vector<core::objects::EditOpsReport::Added>* added,
    std::vector<OpOutcome>* outcomes) {
    if (added == nullptr || outcomes == nullptr) return {};
    for (const auto h : added_layer_handles) {
        const auto oit = ops_by_handle.find(h);
        if (oit == ops_by_handle.end() || oit->second.empty()) continue;
        auto ait = std::find_if(added->begin(), added->end(),
                                [h](const core::objects::EditOpsReport::Added& a) {
                                    return a.handle == h;
                                });
        if (ait == added->end()) continue;
        for (const auto& rec : oit->second) {
            core::objects::LayerRecordPatch patch;
            if (rec.field == edit_ops_detail::LayerRecordOp::Field::kFlags) {
                patch.has_locked = rec.has_locked;
                patch.locked = rec.locked;
                patch.has_on = rec.has_on;
                patch.on = rec.on;
                patch.has_frozen = rec.has_frozen;
                patch.frozen = rec.frozen;
            } else if (rec.field == edit_ops_detail::LayerRecordOp::Field::kColor) {
                patch.has_color = true;
                patch.color = static_cast<std::int16_t>(rec.color);
            } else {
                patch.has_ltype = true;
                patch.ltype_handle = rec.ltype_handle;
            }
            std::string why;
            auto patched = core::objects::PatchLayerRecordFrame(
                ait->frame, 0, version, patch, &why);
            if (!patched) {
                const auto iit = op_indices.find(h);
                if (iit != op_indices.end()) {
                    for (const auto idx : iit->second) {
                        auto& o = (*outcomes)[idx];
                        o.status = OpOutcome::Status::kRejected;
                        o.applied = false;
                        o.reason = "新层 LAYER 记录帧同单补丁失败：" + why;
                    }
                }
                break;
            }
            ait->frame = std::move(*patched);
        }
    }
    return {};
}

std::string PlanSymbolDeletions(
    const core::Document& host_doc, std::span<const std::uint8_t> objects,
    const std::vector<core::objects::ObjectFrame>& frames,
    const std::map<std::uint64_t, std::size_t>& frame_by_handle,
    core::DwgVersion version, const std::vector<EditOp>& ops,
    std::vector<OpOutcome>* outcomes, std::set<std::uint64_t>* pending_delete,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* value_frames,
    std::vector<ValueShift>* value_shifts,
    std::map<std::string, std::uint64_t>* layer_by_name,
    std::set<std::uint64_t>* layer_record_handles) {
    const auto reject = [&](std::size_t i, std::uint64_t handle, std::string reason) {
        auto& o = (*outcomes)[i];
        o.status = OpOutcome::Status::kRejected;
        o.applied = false;
        o.handle = handle;
        o.reason = std::move(reason);
    };

    std::map<std::uint64_t, std::string> layer_name_of;
    std::uint64_t layer_ctrl = 0;
    std::uint64_t block_ctrl = 0;
    std::vector<std::uint64_t> block_ctrl_entries;
    std::map<std::uint64_t, const core::BlockHeaderObject*> block_of;
    std::set<std::uint64_t> insert_blocks;
    for (const auto& e : host_doc.Entities()) {
        if (!e) continue;
        if (e->Type() == core::EntityType::kInsert) {
            const auto* ins = dynamic_cast<const core::Insert*>(e.get());
            if (ins != nullptr && ins->BlockHandle() != 0) insert_blocks.insert(ins->BlockHandle());
        }
    }
    for (const auto& t : host_doc.TableObjects()) {
        if (!t) continue;
        if (const auto* lr = dynamic_cast<const core::LayerRecordObject*>(t.get())) {
            layer_name_of[lr->HandleId()] = lr->Name();
        } else if (const auto* bh = dynamic_cast<const core::BlockHeaderObject*>(t.get())) {
            block_of[bh->HandleId()] = bh;
        } else if (const auto* c =
                       dynamic_cast<const core::SymbolTableControlObject*>(t.get())) {
            if (c->Kind() == core::SymbolTableKind::kLayer) layer_ctrl = c->HandleId();
            else if (c->Kind() == core::SymbolTableKind::kBlock) {
                block_ctrl = c->HandleId();
                for (const auto e : c->Entries()) block_ctrl_entries.push_back(e);
            }
        }
    }
    const auto lcit = frame_by_handle.find(layer_ctrl);
    const auto bcit = frame_by_handle.find(block_ctrl);
    core::objects::LayerControlEntryDelta layer_delta;
    core::objects::BlockControlEntryDelta block_delta;
    std::set<std::uint64_t> local_delete;

    for (std::size_t i = 0; i < ops.size(); ++i) {
        const auto& op = ops[i];
        const bool is_layer = op.kind == EditOp::Kind::kDeleteLayer;
        const bool is_block = op.kind == EditOp::Kind::kDeleteBlock;
        if (!is_layer && !is_block) continue;
        const std::string& selector = is_layer ? op.layer_name : op.block_name;
        std::uint64_t target = op.target;
        if (is_layer) {
            if ((target == 0) == selector.empty()) {
                reject(i, 0, "deleteLayer 须且只须给 layer 或 handle 之一");
                continue;
            }
            if (target == 0 && !LookupNameCI(*layer_by_name, selector, &target)) {
                reject(i, 0, "图层名「" + selector + "」不在本图 LAYER 表");
                continue;
            }
            const auto nit = layer_name_of.find(target);
            if (nit == layer_name_of.end()) {
                reject(i, target, "deleteLayer 的靶不是本图 LAYER 表记录");
                continue;
            }
            std::string folded = nit->second;
            for (auto& c : folded)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (folded == "0" || folded == "defpoints") {
                reject(i, target, "图层「" + nit->second + "」为系统层（0 / Defpoints），不可删除");
                continue;
            }
            bool referenced = false;
            for (const auto& e : host_doc.Entities()) {
                if (e != nullptr && e->LayerHandle() == target) { referenced = true; break; }
            }
            if (!referenced) {
                for (const auto& m : host_doc.StructuralMarkers()) {
                    if (m != nullptr && m->LayerHandle() == target) { referenced = true; break; }
                }
            }
            if (referenced) {
                reject(i, target, "图层「" + nit->second + "」仍被实体引用，不可删除");
                continue;
            }
            if (lcit == frame_by_handle.end() || lcit->second >= frames.size()) {
                reject(i, target, "图内无 LAYER_CONTROL(0x32) 帧（层控摘除无宿主）");
                continue;
            }
            if (pending_delete->count(target) != 0 || local_delete.count(target) != 0) {
                reject(i, target, "图层在本单内被重复删除");
                continue;
            }
            local_delete.insert(target);
            layer_delta.remove.push_back(target);
            (*outcomes)[i].handle = target;

            for (auto it = layer_by_name->begin(); it != layer_by_name->end();) {
                if (it->second == target) it = layer_by_name->erase(it);
                else ++it;
            }
            layer_record_handles->erase(target);
        } else {
            if ((target == 0) == selector.empty()) {
                reject(i, 0, "deleteBlock 须且只须给 name 或 handle 之一");
                continue;
            }
            if (target == 0) {
                for (const auto& [h, bh] : block_of) {
                    (void)h;
                    if (AsciiIEqual(bh->Name(), selector)) { target = h; break; }
                }
                if (target == 0) {
                    reject(i, 0, "找不到块定义「" + selector + "」");
                    continue;
                }
            }
            const auto bit = block_of.find(target);
            if (bit == block_of.end() || bit->second == nullptr) {
                reject(i, target, "deleteBlock 的靶不是本图 BLOCK_HEADER 记录");
                continue;
            }
            const auto* bh = bit->second;
            if (bh->Name().empty() || bh->Name()[0] == '*' || bh->Anonymous() || bh->BlkIsXref()) {
                reject(i, target, "块「" + bh->Name() + "」为系统/布局/匿名/外部参照块，不可删除");
                continue;
            }
            if (std::find(block_ctrl_entries.begin(), block_ctrl_entries.end(), target) ==
                block_ctrl_entries.end()) {
                reject(i, target, "块定义不在 BLOCK_CONTROL 条目向量内");
                continue;
            }
            if (insert_blocks.count(target) != 0) {
                reject(i, target, "块「" + bh->Name() + "」仍被 INSERT 引用，不可删除");
                continue;
            }
            if (!bh->OwnedResolved()) {
                reject(i, target, "块内成员向量未解出（删除会留悬空成员）");
                continue;
            }
            if (bcit == frame_by_handle.end() || bcit->second >= frames.size()) {
                reject(i, target, "图内无 BLOCK_CONTROL(0x30) 帧（块控摘除无宿主）");
                continue;
            }
            if (pending_delete->count(target) != 0 || local_delete.count(target) != 0) {
                reject(i, target, "块定义在本单内被重复删除");
                continue;
            }
            local_delete.insert(target);
            for (const auto h : bh->OwnedHandles()) local_delete.insert(h);
            for (const auto& m : host_doc.StructuralMarkers()) {
                if (m != nullptr && m->OwnerHandle() == target)
                    local_delete.insert(m->HandleId());
            }
            block_delta.remove.push_back(target);
            (*outcomes)[i].handle = target;
        }
    }
    if (layer_delta.remove.empty() && block_delta.remove.empty()) return {};

    const auto merge_control = [&](std::uint64_t ctrl, std::size_t frame_idx,
                                   std::vector<std::uint8_t> patched) {
        const auto& f = frames[frame_idx];
        const std::uint64_t old_end = static_cast<std::uint64_t>(f.BodyEnd()) + 2;
        value_shifts->push_back(
            {old_end, static_cast<std::int64_t>(patched.size()) -
                          static_cast<std::int64_t>(old_end - f.MsStart())});
        (*value_frames)[ctrl] = std::move(patched);
    };
    if (!layer_delta.remove.empty()) {
        std::string why;
        auto patched = core::objects::PatchLayerControlEntries(
            objects, frames[lcit->second].MsStart(), version, layer_delta, &why);
        if (!patched) return "LAYER_CONTROL 条目摘除失败：" + why;
        merge_control(layer_ctrl, lcit->second, std::move(*patched));
    }
    if (!block_delta.remove.empty()) {
        std::string why;
        auto patched = core::objects::PatchBlockControlRemoveEntries(
            objects, frames[bcit->second].MsStart(), version, block_delta.remove, &why);
        if (!patched) return "BLOCK_CONTROL 条目摘除失败：" + why;
        merge_control(block_ctrl, bcit->second, std::move(*patched));
    }
    pending_delete->insert(local_delete.begin(), local_delete.end());
    return {};
}

}
