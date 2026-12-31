#include "edit_ops_layout.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/document.hpp"
#include "edit_ops_apply_internal.hpp"
#include "dwg/core/format/container_r2000.hpp"
#include "dwg/core/format/container_r2004.hpp"
#include "dwg/core/format/container_r2007.hpp"
#include "dwg/core/format/r2004_writer.hpp"
#include "dwg/core/format/r2007_writer.hpp"
#include "dwg/core/format/r2010_writer.hpp"
#include "dwg/core/format/r2013_writer.hpp"
#include "dwg/core/format/r2018_writer.hpp"
#include "dwg/core/model/entities/symbol_tables.hpp"
#include "dwg/core/objects/handle_map.hpp"
#include "dwg/core/objects/layout_frame_codec.hpp"
#include "dwg/core/objects/layout_ops.hpp"
#include "dwg/core/objects/object_frame.hpp"
#include "dwg/core/objects/object_rescan.hpp"
#include "dwg/core/objects/object_walker.hpp"
#include "dwg/core/version.hpp"
#include "edit_ops_apply_internal.hpp"

namespace dwg::api {

namespace {

namespace core = dwg::core;

std::string Hex64(std::uint64_t v) {
    static const char* kD = "0123456789ABCDEF";
    std::string s;
    do {
        s.insert(s.begin(), kD[v & 0xF]);
        v >>= 4;
    } while (v != 0);
    return s;
}

std::string TrimCopy(const std::string& s) {
    std::size_t b = 0, e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) ++b;
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n'))
        --e;
    return s.substr(b, e - b);
}

bool NameEqualsIgnoreCase(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto la = static_cast<char>(std::tolower(static_cast<unsigned char>(a[i])));
        const auto lb = static_cast<char>(std::tolower(static_cast<unsigned char>(b[i])));
        if (la != lb) return false;
    }
    return true;
}

bool ParseSections(const std::vector<std::uint8_t>& file, core::DwgVersion version,
                   std::vector<std::uint8_t>* objects, std::vector<std::uint8_t>* handles,
                   std::string* why) {
    core::Diagnostics diags;
    if (version == core::DwgVersion::kAc1021) {
        auto c = core::format::ContainerR2007::TryParse(file, diags);
        if (!c) {
            *why = "R2007 容器解析失败\n" + diags.ToText();
            return false;
        }
        auto o = c->ReadSection(file, "AcDb:AcDbObjects", diags);
        auto h = c->ReadSection(file, "AcDb:Handles", diags);
        if (!o || !h) {
            *why = "AcDb:AcDbObjects / AcDb:Handles 节取不出";
            return false;
        }
        *objects = std::move(o->MutableData());
        *handles = std::move(h->MutableData());
        return true;
    }
    auto c = core::format::ContainerR2004::TryParse(file, version, diags);
    if (!c) {
        *why = "R2004 容器解析失败\n" + diags.ToText();
        return false;
    }
    const core::format::Section* o = c->FindSection("AcDb:AcDbObjects");
    const core::format::Section* h = c->FindSection("AcDb:Handles");
    if (o == nullptr || h == nullptr) {
        *why = "AcDb:AcDbObjects / AcDb:Handles 节取不出";
        return false;
    }
    *objects = o->Data();
    *handles = h->Data();
    return true;
}

bool WalkFrames(const std::vector<std::uint8_t>& objects,
                const std::vector<std::uint8_t>& handles, core::DwgVersion version,
                std::vector<core::objects::ObjectFrame>* frames, std::string* why) {
    core::Diagnostics diags;
    const auto map_raw = core::objects::ParseHandleOffsets(handles, diags);
    std::vector<std::pair<std::uint64_t, std::uint32_t>> map_pairs;
    std::set<std::uint32_t> seen;
    for (const auto& m : map_raw) {
        if (m.offset != 0 && static_cast<std::uint64_t>(m.offset) + 2 < objects.size()) {
            map_pairs.emplace_back(m.handle, m.offset);
            seen.insert(m.offset);
        }
    }
    const auto rescan = core::objects::RescanUnmappedObjects(objects, version, seen, diags);
    for (const auto& f : rescan.frames) map_pairs.emplace_back(f.Handle(), f.MsStart());
    core::Diagnostics walk_diags;
    auto walk = core::objects::WalkObjects(objects, map_pairs, version, walk_diags);
    if (walk.frames.empty()) {
        *why = "对象流无可定位帧";
        return false;
    }
    *frames = std::move(walk.frames);
    return true;
}

std::span<const std::uint8_t> FrameSpan(std::span<const std::uint8_t> objects,
                                        const core::objects::ObjectFrame& f) {
    return std::span<const std::uint8_t>(objects.data() + f.MsStart(),
                                         static_cast<std::size_t>(f.BodyEnd()) + 2 -
                                             f.MsStart());
}

}

std::string PlanLayoutRenames(
    const core::Document& host_doc, std::span<const std::uint8_t> objects,
    const std::vector<core::objects::ObjectFrame>& frames, const std::vector<EditOp>& ops,
    std::vector<OpOutcome>* outcomes,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* rename_frames) {

    std::map<std::uint64_t, std::string> names = core::objects::LayoutDisplayNames(host_doc);
    std::map<std::uint64_t, const core::LayoutRecordObject*> record_of;
    for (const auto& t : host_doc.TableObjects()) {
        if (const auto* l = dynamic_cast<const core::LayoutRecordObject*>(t.get()))
            record_of[l->HandleId()] = l;
    }
    std::map<std::uint64_t, const core::objects::ObjectFrame*> frame_of;
    for (const auto& f : frames) frame_of[f.Handle()] = &f;
    const std::uint64_t model_space = core::objects::ModelSpaceBlockHandle(host_doc);

    for (std::size_t i = 0; i < ops.size(); ++i) {
        if (ops[i].kind != EditOp::Kind::kRenameLayout) continue;
        const auto reject = [&](std::uint64_t handle, std::string reason) {
            auto& o = (*outcomes)[i];
            o.status = OpOutcome::Status::kRejected;
            o.applied = false;
            o.handle = handle;
            o.reason = std::move(reason);
        };
        const std::string old_name = TrimCopy(ops[i].layout_name);
        const std::string new_name = TrimCopy(ops[i].new_layout_name);
        if (new_name.empty()) {
            reject(0, "新布局名不能为空");
            continue;
        }

        const core::LayoutRecordObject* target = nullptr;
        std::uint64_t target_handle = 0;
        for (const auto& [handle, display] : names) {
            if (!NameEqualsIgnoreCase(display, old_name)) continue;
            target_handle = handle;
            target = record_of[handle];
            break;
        }
        if (target == nullptr) {
            reject(0, "找不到布局「" + old_name + "」");
            continue;
        }

        if (target->BlockHeaderRef() != 0 && target->BlockHeaderRef() == model_space) {
            reject(target_handle, "模型空间不可改名");
            continue;
        }

        std::uint64_t clash = 0;
        for (const auto& [handle, display] : names) {
            if (NameEqualsIgnoreCase(display, new_name)) {
                clash = handle;
                break;
            }
        }
        if (clash != 0) {
            reject(target_handle, clash == target_handle
                                      ? "新名「" + new_name + "」与现名相同"
                                      : "布局名「" + new_name + "」已存在");
            continue;
        }

        const auto fit = frame_of.find(target_handle);
        if (fit == frame_of.end()) {
            reject(target_handle, "句柄 0x" + Hex64(target_handle) + " 不在本图对象流");
            continue;
        }
        std::vector<std::uint8_t> out;
        std::string why;
        const bool streamed = core::IsR2007Plus(host_doc.Version());
        const bool renamed = streamed
            ? core::objects::BuildRenamedLayoutFrameStreamed(
                  host_doc.Version(), FrameSpan(objects, *fit->second),
                  static_cast<std::int64_t>(fit->second->MsStart()) * 8,
                  target->LayoutNameBit(), new_name, target->LayoutName(), &out, &why)
            : core::objects::BuildRenamedLayoutFrame(
                  FrameSpan(objects, *fit->second),
                  static_cast<std::int64_t>(fit->second->MsStart()) * 8,
                  target->LayoutNameBit(), new_name, target->LayoutName(),
                  host_doc.Codepage(), &out, &why);
        if (!renamed) {
            reject(target_handle, why);
            continue;
        }
        names[target_handle] = new_name;
        (*outcomes)[i].handle = target_handle;
        (*rename_frames)[target_handle] = std::move(out);
    }
    return {};
}

std::string PlanLayoutAddsDeletes(
    const core::Document& host_doc, const std::vector<core::objects::ObjectFrame>& frames,
    const std::vector<EditOp>& ops, core::DwgVersion version,
    const core::objects::FrameContext& ctx, std::vector<OpOutcome>* outcomes,
    LayoutFamilyPlan* plan, std::uint64_t* next_handle) {
    if (plan == nullptr || next_handle == nullptr) return "内部错误：布局增删规划账缺席";
    std::map<std::uint64_t, std::string> names = core::objects::LayoutDisplayNames(host_doc);
    std::map<std::uint64_t, const core::LayoutRecordObject*> record_of;
    std::map<std::uint64_t, const core::BlockHeaderObject*> block_of;
    std::uint64_t control_handle = 0;
    std::uint64_t paper_container = 0;
    int max_paper_ordinal = 0;
    std::set<std::string> used_paper_names;
    for (const auto& t : host_doc.TableObjects()) {
        if (t == nullptr) continue;
        if (const auto* l = dynamic_cast<const core::LayoutRecordObject*>(t.get())) {
            record_of[l->HandleId()] = l;
        } else if (const auto* b = dynamic_cast<const core::BlockHeaderObject*>(t.get())) {
            block_of[b->HandleId()] = b;
            const std::string& n = b->Name();
            if (n.rfind("*Paper_Space", 0) == 0) {
                used_paper_names.insert(n);
                try {
                    max_paper_ordinal = std::max(
                        max_paper_ordinal, std::stoi(n.substr(12)));
                } catch (...) {

                }
            }
        } else if (const auto* c =
                       dynamic_cast<const core::SymbolTableControlObject*>(t.get());
                   c != nullptr && c->Kind() == core::SymbolTableKind::kBlock) {
            control_handle = c->HandleId();
            if (c->ExtraRefs().size() >= 2) paper_container = c->ExtraRefs()[1];
        }
    }
    std::set<std::uint64_t> known_handles;
    for (const auto& f : frames) known_handles.insert(f.Handle());
    const std::uint64_t model_space = core::objects::ModelSpaceBlockHandle(host_doc);
    int paper_count = 0;
    for (const auto& [h, name] : record_of) {
        (void)name;
        const auto* lay = record_of[h];
        if (lay != nullptr && lay->BlockHeaderRef() != 0 &&
            lay->BlockHeaderRef() != model_space) {
            ++paper_count;
        }
    }
    std::uint64_t next = *next_handle;

    for (std::size_t i = 0; i < ops.size(); ++i) {
        const bool is_add = ops[i].kind == EditOp::Kind::kAddLayout;
        const bool is_del = ops[i].kind == EditOp::Kind::kDeleteLayout;
        if (!is_add && !is_del) continue;
        const auto reject = [&](std::uint64_t handle, std::string reason) {
            auto& o = (*outcomes)[i];
            o.status = OpOutcome::Status::kRejected;
            o.applied = false;
            o.handle = handle;
            o.reason = std::move(reason);
        };
        const std::string name = TrimCopy(ops[i].layout_name);
        if (is_add) {
            if (version == core::DwgVersion::kAc1015) {
                reject(0, "射程外：addLayout 只在 AC1018 / AC1021 / R2010+ 目标上放行"
                          "（AC1015 R2000 骨架无类表 502）");
                continue;
            }
            if (name.empty()) {
                reject(0, "新布局名不能为空");
                continue;
            }
            if (name.front() == '*') {
                reject(0, "布局名不能以 '*' 开头（系统名空间）");
                continue;
            }
            bool clash = false;
            for (const auto& [h, display] : names) {
                (void)h;
                if (NameEqualsIgnoreCase(display, name)) clash = true;
            }
            if (clash) {
                reject(0, "布局名「" + name + "」已存在");
                continue;
            }
            if (control_handle == 0) {
                reject(0, "图内无 BLOCK_CONTROL(0x30) 条目捕获面，addLayout 不能落笔");
                continue;
            }
            const std::uint64_t first = next + 1;
            int paper_ordinal = max_paper_ordinal + 1;
            auto paper_name = [&]() {
                for (;; ++paper_ordinal) {
                    std::string candidate = "*Paper_Space" + std::to_string(paper_ordinal);
                    if (used_paper_names.count(candidate) == 0) return candidate;
                }
            }();
            used_paper_names.insert(paper_name);
            max_paper_ordinal = std::max(max_paper_ordinal, paper_ordinal);
            core::objects::LayoutAdditionFrames built;
            std::string why;
            auto frames_opt = core::objects::BuildPaperLayoutFrames(
                version, first, name, paper_name, control_handle, ctx, &why);
            if (!frames_opt) {
                reject(0, why);
                continue;
            }
            built = std::move(*frames_opt);
            bool handle_clash = false;
            for (const auto& f : built.frames) {
                if (known_handles.count(f.handle) != 0) handle_clash = true;
            }
            if (handle_clash) {
                reject(0, "落点句柄须为本图最大句柄之上的新句柄（尾接）");
                continue;
            }
            for (auto& f : built.frames) {
                known_handles.insert(f.handle);
                next = std::max(next, f.handle + 1);
                plan->added.push_back({f.handle, f.type_code, std::move(f.bytes)});
                if (f.handle != built.layout_handle) {
                    plan->auxiliary_handles.insert(f.handle);
                }
            }
            plan->control_delta.add.push_back(built.block_header_handle);
            names[built.layout_handle] = name;
            ++paper_count;
            (*outcomes)[i].handle = built.layout_handle;
            continue;
        }

        std::uint64_t target = 0;
        for (const auto& [h, display] : names) {
            if (NameEqualsIgnoreCase(display, name)) {
                target = h;
                break;
            }
        }
        if (target == 0) {
            reject(0, "找不到布局「" + name + "」");
            continue;
        }
        const auto* lay = record_of[target];
        if (lay == nullptr) {
            reject(target, "LAYOUT 记录未解析");
            continue;
        }
        const std::uint64_t block_header = lay->BlockHeaderRef();
        if (block_header == 0 || block_header == model_space) {
            reject(target, "模型空间不可删除");
            continue;
        }
        if (block_header == paper_container) {
            reject(target, "图纸空间容器块不可删除（块控硬引用）");
            continue;
        }
        if (paper_count <= 1) {
            reject(target, "最后一个纸面布局不可删除");
            continue;
        }
        const auto bit = block_of.find(block_header);
        if (bit == block_of.end() || bit->second == nullptr ||
            !bit->second->OwnedResolved()) {
            reject(target, "纸面 block_header 未解析（删除会留下悬空块控引用）");
            continue;
        }
        if (known_handles.count(target) == 0 || known_handles.count(block_header) == 0) {
            reject(target, "待删布局或其块头不在本图对象流");
            continue;
        }
        if (plan->pending_delete.count(target) != 0 ||
            plan->pending_delete.count(block_header) != 0) {
            reject(target, "布局在本单内被重复删除");
            continue;
        }
        plan->pending_delete.insert(target);
        plan->pending_delete.insert(block_header);
        for (const auto owned : bit->second->OwnedHandles()) {
            plan->pending_delete.insert(owned);
        }
        plan->control_delta.remove.push_back(block_header);
        names.erase(target);
        --paper_count;
        (*outcomes)[i].handle = target;
    }
    *next_handle = next;
    return {};
}

std::string ApplyLayoutFamilyAddsDeletes(
    const core::Document& host_doc, std::span<const std::uint8_t> objects,
    const std::vector<core::objects::ObjectFrame>& frames, const std::vector<EditOp>& ops,
    core::DwgVersion version, const core::objects::FrameContext& ctx,
    std::vector<OpOutcome>* outcomes, LayoutFamilyPlan* plan,
    std::vector<core::objects::EditOpsReport::Added>* added,
    std::set<std::uint64_t>* pending_delete, std::set<std::uint64_t>* auxiliary_handles,
    std::vector<std::pair<std::uint64_t, std::vector<std::uint8_t>>>* control_patches,
    std::set<std::uint64_t>* used_new_handles, std::uint64_t* max_handle) {
    if (!control_patches->empty()) {
        return "BLOCK_CONTROL 条目向量同单多刀（布局族与块定义/标注块）暂不支持（须分单）";
    }
    std::uint64_t layout_next_handle = *max_handle;
    const std::string layout_why = PlanLayoutAddsDeletes(
        host_doc, frames, ops, version, ctx, outcomes, plan, &layout_next_handle);
    if (!layout_why.empty()) return layout_why;
    *max_handle = layout_next_handle;
    for (const auto& a : plan->added) {
        used_new_handles->insert(a.handle);
        added->push_back(a);
    }
    pending_delete->insert(plan->pending_delete.begin(), plan->pending_delete.end());
    auxiliary_handles->insert(plan->auxiliary_handles.begin(),
                              plan->auxiliary_handles.end());
    if (plan->control_delta.add.empty() && plan->control_delta.remove.empty()) return {};
    const auto ctrl = std::find_if(
        frames.begin(), frames.end(),
        [](const core::objects::ObjectFrame& f) { return f.TypeCode() == 0x30; });
    if (ctrl == frames.end()) {
        return "图内无 BLOCK_CONTROL(0x30) 帧（布局族条目刀无宿主）";
    }
    std::string ctrl_why;
    auto patched = core::objects::PatchBlockControlEntries(
        objects, ctrl->MsStart(), version, plan->control_delta, &ctrl_why);
    if (!patched) return "BLOCK_CONTROL 条目刀失败：" + ctrl_why;
    control_patches->emplace_back(ctrl->Handle(), std::move(*patched));
    return {};
}

std::string VerifyLayoutFamilyProduct(
    const std::string& out_path, const std::vector<std::uint8_t>& built,
    const std::vector<EditOp>& ops, const LayoutFamilyPlan& plan) {
    core::Document product = core::Document::LoadFromBytes(out_path, built);
    if (product.DiagnosticList().HasErrors()) {
        return "布局族产物回读有错（重开 0 错判据不过）\n" +
               product.DiagnosticList().ToText();
    }
    const auto names = core::objects::LayoutDisplayNames(product);
    auto trim = [](std::string s) {
        const auto is_space = [](unsigned char c) {
            return c == ' ' || c == '\t' || c == '\r' || c == '\n';
        };
        while (!s.empty() && is_space(s.front())) s.erase(s.begin());
        while (!s.empty() && is_space(s.back())) s.pop_back();
        return s;
    };
    for (std::size_t i = 0; i < ops.size(); ++i) {
        const std::string wanted = trim(ops[i].layout_name);
        bool found = false;
        for (const auto& [h, n] : names) {
            (void)h;
            if (n == wanted) found = true;
        }
        if (ops[i].kind == EditOp::Kind::kAddLayout && !found) {
            return "布局族自证不合：新增布局「" + wanted + "」缺席";
        }
        if (ops[i].kind == EditOp::Kind::kDeleteLayout && found) {
            return "布局族自证不合：被删布局「" + wanted + "」仍在场";
        }
    }
    for (const auto& t : product.TableObjects()) {
        const auto* ctrl = dynamic_cast<const core::SymbolTableControlObject*>(t.get());
        if (ctrl == nullptr || ctrl->Kind() != core::SymbolTableKind::kBlock) continue;
        std::set<std::uint64_t> entries;
        for (const auto h : ctrl->Entries()) entries.insert(h);
        for (const auto h : plan.control_delta.add) {
            if (entries.count(h) == 0) {
                return "布局族自证不合：新块头 0x" + Hex64(h) + " 未登记进 BLOCK_CONTROL";
            }
        }
        for (const auto h : plan.control_delta.remove) {
            if (entries.count(h) != 0) {
                return "布局族自证不合：被删块头 0x" + Hex64(h) + " 仍留在 BLOCK_CONTROL";
            }
        }
        break;
    }
    return {};
}

std::string ApplyViewFitPass(const std::string& source_name,
                             const std::vector<std::uint8_t>& first_product,
                             const std::vector<EditOp>& ops, std::vector<OpOutcome>* outcomes,
                             std::vector<std::uint8_t>* final_bytes) {
    if (first_product.size() < 6) return "fitView 第二段：第一段产物读不进";
    const auto version = core::ParseVersionSignature(
        std::string_view(reinterpret_cast<const char*>(first_product.data()), 6));
    std::vector<std::uint8_t> objects;
    std::vector<std::uint8_t> handles;
    std::string why;
    if (!ParseSections(first_product, version, &objects, &handles, &why)) return why;
    std::vector<core::objects::ObjectFrame> frames;
    if (!WalkFrames(objects, handles, version, &frames, &why)) return why;

    core::Document fit_doc = core::Document::LoadFromBytes(source_name, first_product);
    std::map<std::uint64_t, std::vector<std::uint8_t>> fit_frames;
    std::map<std::size_t, core::objects::ViewFitPlan> plans;
    const std::string plan_why =
        PlanViewFits(fit_doc, objects, frames, ops, outcomes, &fit_frames, &plans);
    if (!plan_why.empty()) return plan_why;
    for (const auto& o : *outcomes) {
        if (o.status == OpOutcome::Status::kRejected && ops[o.index].kind == EditOp::Kind::kFitView) {
            return "fitView 预判失败（第 " + std::to_string(o.index + 1) + " 枚：" + o.reason +
                   "）⇒ 相机不改、整单退回";
        }
    }
    if (fit_frames.empty()) return "fitView 第二段：没有可落地的取景登记";

    for (const auto& [handle, bytes] : fit_frames) {
        bool found = false;
        for (const auto& f : frames) {
            if (f.Handle() != handle) continue;
            const std::size_t start = f.MsStart();
            const std::size_t end = static_cast<std::size_t>(f.BodyEnd()) + 2;
            if (end - start != bytes.size()) return "fitView 第二段：帧长自证不合（同长刀被推翻）";
            std::copy(bytes.begin(), bytes.end(), objects.begin() + static_cast<std::ptrdiff_t>(start));
            found = true;
            break;
        }
        if (!found) return "fitView 第二段：取景句柄 0x" + Hex64(handle) + " 不在产物对象流";
    }
    bool objects_sent = false;
    core::Diagnostics diags;
    const core::format::SectionTransform transform =
        [&](const core::format::SectionEditInput& in)
        -> std::optional<std::vector<std::uint8_t>> {
        if (in.name == "AcDb:AcDbObjects" && !objects_sent) {
            objects_sent = true;
            return objects;
        }
        return std::nullopt;
    };
    std::optional<std::vector<std::uint8_t>> built;

    if (version == core::DwgVersion::kAc1021) {
        built = core::format::R2007Writer::TryBuild(first_product, diags, transform);
    } else if (version == core::DwgVersion::kAc1024) {
        built = core::format::R2010Writer::TryBuild(first_product, diags, transform);
    } else if (version == core::DwgVersion::kAc1027) {
        built = core::format::R2013Writer::TryBuild(first_product, diags, transform);
    } else if (version == core::DwgVersion::kAc1032) {
        built = core::format::R2018Writer::TryBuild(first_product, diags, transform);
    } else {
        built = core::format::R2004Writer::TryBuild(first_product, diags, transform);
    }
    if (!built) {
        return "fitView 第二段容器重建失败（" + std::to_string(diags.Count()) + " 条诊断）\n" +
               diags.ToText();
    }

    core::Document product = core::Document::LoadFromBytes(source_name, *built);
    for (const auto& [index, plan] : plans) {
        const core::VportRecordObject* vport = nullptr;
        for (const auto& t : product.TableObjects()) {
            const auto* v = dynamic_cast<const core::VportRecordObject*>(t.get());
            if (v != nullptr && v->HandleId() == plan.vport_handle) {
                vport = v;
                break;
            }
        }
        if (vport == nullptr) {
            return "自证不合：产物回读里 VPORT h=0x" + Hex64(plan.vport_handle) + " 缺席（帧被改坏）";
        }
        if (vport->ViewSize() != plan.view_size || vport->ViewWidth() != plan.view_width ||
            vport->ViewCenterX() != plan.center_x || vport->ViewCenterY() != plan.center_y) {
            return "自证不合：产物回读 h=0x" + Hex64(plan.vport_handle) + " VIEWSIZE " +
                   std::to_string(vport->ViewSize()) + "/" + std::to_string(plan.view_size) +
                   " width " + std::to_string(vport->ViewWidth()) + "/" +
                   std::to_string(plan.view_width) + " ctr(" +
                   std::to_string(vport->ViewCenterX()) + "," + std::to_string(vport->ViewCenterY()) +
                   ")/(" + std::to_string(plan.center_x) + "," + std::to_string(plan.center_y) + ")";
        }
        (void)index;
    }
    *final_bytes = std::move(*built);
    return {};
}

const char* R2000StructuralGate(const core::DwgVersion version, const bool has_transplant,
                                const bool has_table_shrink,
                                const bool has_table_row_remove, const bool has_table_row_insert,
                                const bool has_table_col_insert, const bool has_layout_add,
                                const bool has_layout_delete) {
    (void)has_table_shrink;

    if ((has_layout_add || has_layout_delete) && version == core::DwgVersion::kAc1015) {
        return "射程外：addLayout/deleteLayout 只在 AC1018 / AC1021 / R2010+ 目标上放行"
               "（AC1015 R2000 骨架无类表 502）；整单未落盘";
    }
    if (has_transplant && version == core::DwgVersion::kAc1015) {
        return "R2000（AC1015）的 transplantTable 腿未接入（另票）；现服务 R2004 家族与 "
               "AC1021";
    }

    if (has_table_row_remove && version == core::DwgVersion::kAc1015) {
        return "R2000（AC1015）的 removeTableRowsAt 腿未接入（另票）；现服务 R2004 家族与 "
               "AC1021";
    }
    if (has_table_row_insert && version == core::DwgVersion::kAc1015) {
        return "R2000（AC1015）的 addTableEmptyRows 腿未接入（另票）；现服务 R2004 家族与 "
               "AC1021";
    }
    if (has_table_col_insert && version == core::DwgVersion::kAc1015) {
        return "R2000（AC1015）的 addTableEmptyColumns 腿未接入（另票）；现服务 R2004 家族 "
               "与 AC1021";
    }
    return nullptr;
}

const char* LayoutFamilyVersionGate(const core::DwgVersion version, const bool has_view_fit,
                                    const bool has_layout_rename) {
    (void)has_view_fit;
    if (has_layout_rename && version == core::DwgVersion::kAc1015) {
        return "R2000（AC1015）的 renameLayout 腿未接入（另票）；fitView 已服务 R2000";
    }
    return nullptr;
}

}
