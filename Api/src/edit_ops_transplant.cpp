#include "edit_ops_transplant.hpp"

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <sstream>

#include "dwg/core/document.hpp"
#include "dwg/core/format/container_r2000.hpp"
#include "dwg/core/format/container_r2004.hpp"
#include "dwg/core/format/container_r2007.hpp"
#include "dwg/core/model/entities/insert.hpp"
#include "dwg/core/model/entities/object_records.hpp"
#include "dwg/core/model/entities/symbol_tables.hpp"
#include "dwg/core/model/entities/table.hpp"
#include "dwg/core/model/entities/table_content.hpp"
#include "dwg/core/objects/handle_map.hpp"
#include "dwg/core/objects/object_frame_rekey.hpp"
#include "dwg/core/objects/object_rescan.hpp"
#include "dwg/core/objects/object_walker.hpp"
#include "dwg/core/objects/table_decor_flatten.hpp"
#include "dwg/core/objects/xrecord_frame_codec.hpp"
#include "edit_ops_apply_internal.hpp"
#include "edit_ops_table_shared.hpp"
#include "write_export_internal.hpp"

#include <functional>

namespace dwg::api::edit_ops_detail {
namespace {

namespace core = dwg::core;
namespace objects = dwg::core::objects;

using core::DwgVersion;

std::string SliceDonorFrames(const std::vector<std::uint8_t>& donor_bytes, DwgVersion version,
                             std::map<std::uint64_t, std::vector<std::uint8_t>>* frames,
                             std::map<std::uint64_t, std::int64_t>* frame_start_bits,
                             std::map<std::uint64_t, std::int16_t>* frame_types,
                             std::string* why) {
    core::Diagnostics diags;
    std::vector<std::uint8_t> objects;
    std::vector<std::uint8_t> handles;
    if (version == DwgVersion::kAc1021) {
        auto c = core::format::ContainerR2007::TryParse(donor_bytes, diags);
        if (!c) {
            *why = "射程外：参照图容器解析失败（R2007）\n" + diags.ToText();
            return *why;
        }
        auto o = c->ReadSection(donor_bytes, "AcDb:AcDbObjects", diags);
        auto h = c->ReadSection(donor_bytes, "AcDb:Handles", diags);
        if (!o || !h) {
            *why = "射程外：参照图缺 AcDb:AcDbObjects 或 AcDb:Handles 节";
            return *why;
        }
        objects = std::move(o->MutableData());
        handles = std::move(h->MutableData());
    } else if (core::IsR2004Plus(version)) {
        auto c = core::format::ContainerR2004::TryParse(donor_bytes, version, diags);
        if (!c) {
            *why = "射程外：参照图容器解析失败（R2004 家族）\n" + diags.ToText();
            return *why;
        }
        const core::format::Section* o = c->FindSection("AcDb:AcDbObjects");
        const core::format::Section* h = c->FindSection("AcDb:Handles");
        if (o == nullptr || h == nullptr) {
            *why = "射程外：参照图缺 AcDb:AcDbObjects 或 AcDb:Handles 节";
            return *why;
        }
        objects = o->Data();
        handles = h->Data();
    } else if (version == DwgVersion::kAc1015) {
        auto c = core::format::ContainerR2000::TryParse(donor_bytes, diags);
        if (!c) {
            *why = "射程外：参照图容器解析失败（R2000）\n" + diags.ToText();
            return *why;
        }

        objects = donor_bytes;
        const auto& omap = c->ObjectMap();
        std::vector<std::pair<std::uint64_t, std::uint32_t>> pairs(omap.begin(), omap.end());
        core::Diagnostics wdiags;
        auto walk = objects::WalkObjects(objects, pairs, version, wdiags);
        for (const auto& f : walk.frames) {
            const std::uint64_t end = static_cast<std::uint64_t>(f.BodyEnd()) + 2;
            if (f.MsStart() >= donor_bytes.size() || end > donor_bytes.size()) continue;
            frames->emplace(f.Handle(),
                            std::vector<std::uint8_t>(donor_bytes.begin() + f.MsStart(),
                                                      donor_bytes.begin() + end));
            frame_start_bits->emplace(f.Handle(),
                                      static_cast<std::int64_t>(f.MsStart()) * 8);
            frame_types->emplace(f.Handle(), f.TypeCode());
        }
        return {};
    } else {
        *why = "射程外：参照图容器版本不在切帧射程（只切过 R2000/R2004 家族）";
        return *why;
    }

    const auto map_raw = objects::ParseHandleOffsets(handles, diags);
    std::vector<std::pair<std::uint64_t, std::uint32_t>> map_pairs;
    std::set<std::uint32_t> seen;
    for (const auto& m : map_raw) {
        if (m.offset != 0 && static_cast<std::uint64_t>(m.offset) + 2 < objects.size()) {
            map_pairs.emplace_back(m.handle, m.offset);
            seen.insert(m.offset);
        }
    }
    const auto rescan = objects::RescanUnmappedObjects(objects, version, seen, diags);
    core::Diagnostics wdiags;
    auto walk = objects::WalkObjects(objects, map_pairs, version, wdiags);
    for (const auto& f : rescan.frames) walk.frames.push_back(f);
    for (const auto& f : walk.frames) {
        const std::uint64_t end = static_cast<std::uint64_t>(f.BodyEnd()) + 2;
        if (f.MsStart() >= objects.size() || end > objects.size()) continue;
        frames->emplace(f.Handle(),
                        std::vector<std::uint8_t>(objects.begin() + f.MsStart(),
                                                  objects.begin() + end));
        frame_start_bits->emplace(f.Handle(), static_cast<std::int64_t>(f.MsStart()) * 8);
        frame_types->emplace(f.Handle(), f.TypeCode());
    }
    return {};
}

}

const core::XRecordObject* FindXRecord(const core::Document& doc, std::uint64_t handle) {
    const std::vector<std::unique_ptr<core::Entity>>* lists[] = {
        &doc.CompanionObjects(), &doc.TableObjects(), &doc.Entities()};
    for (const auto* list : lists) {
        for (const auto& e : *list) {
            if (e == nullptr || e->HandleId() != handle) continue;
            return dynamic_cast<const core::XRecordObject*>(e.get());
        }
    }
    return nullptr;
}

std::string PlanTransplantTable(
    const core::Document& target_doc, const std::vector<std::uint8_t>& target_objects,
    const std::vector<core::objects::ObjectFrame>& target_frames, DwgVersion target_version,
    const EditOp& op, const std::set<std::uint64_t>& value_edit_handles,
    const std::set<std::uint64_t>& pending_delete,
    const std::set<std::uint64_t>& layer_edit_handles,
    const std::set<std::uint64_t>& already_transplanted, std::uint64_t max_handle,
    std::uint64_t target_block_control_handle, TransplantPlan* plan) {
    const core::objects::EditOp core_op = ToCore(op);

    if (core_op.table_rows < 1 || core_op.table_cols < 1)
        return "射程外：期望行列 " + std::to_string(core_op.table_rows) + "×" +
               std::to_string(core_op.table_cols) + " 非法（须 ≥1）。";
    if (op.reference_path.empty())
        return "射程外：transplantTable 未给参照图路径。";
    bool ok = false;
    const auto donor_bytes = ReadWhole(op.reference_path, &ok);
    if (!ok || donor_bytes.size() < 6)
        return "射程外：参照图打不开（" + op.reference_path + "）。";

    const DwgVersion donor_version = core::ParseVersionSignature(std::string_view(
        reinterpret_cast<const char*>(donor_bytes.data()), 6));
    if (donor_version != target_version)
        return "射程外：参照图版本 " +
               std::string(core::VersionSignature(donor_version)) + " ≠ 目标 " +
               std::string(core::VersionSignature(target_version)) +
               " ⇒ 帧布局不同，整帧搬运不成立。";

    std::map<std::uint64_t, std::vector<std::uint8_t>> donor_frames;
    std::map<std::uint64_t, std::int64_t> frame_start_bits;
    std::map<std::uint64_t, std::int16_t> donor_frame_types;
    {
        std::string slice_why;
        const std::string slice_err =
            SliceDonorFrames(donor_bytes, donor_version, &donor_frames, &frame_start_bits,
                             &donor_frame_types, &slice_why);
        if (!slice_err.empty()) return slice_err;
    }
    const core::Document donor_doc =
        core::Document::LoadFromBytes(op.reference_path, donor_bytes);

    TableTriple tgt{};
    TableTriple don{};
    const core::Table* tgt_table = nullptr;
    const core::Table* don_table = nullptr;
    if (std::string why = ResolveTriple(target_doc, op.target, "本图", std::nullopt, &tgt,
                                        &tgt_table);
        !why.empty())
        return why;
    if (std::string why = ResolveTriple(donor_doc, op.reference_table_handle, "参照图",
                                        std::make_pair(core_op.table_rows, core_op.table_cols),
                                        &don, &don_table);
        !why.empty())
        return why;
    if (tgt_table == nullptr || don_table == nullptr)
        return "射程外：两侧 530 的表实体投影缺失 ⇒ 伴生链无从核对。";

    std::vector<std::pair<std::uint64_t, std::uint64_t>> faces{
        {don.table, tgt.table}, {don.content, tgt.content}, {don.geometry, tgt.geometry}};

    bool replace_mode = false;
    {
        const core::XRecordObject* xrec =
            FindXRecord(target_doc, tgt_table->Companion().xrecord_handle);
        if (xrec != nullptr) {
            for (const auto& item : xrec->Items()) {

                if (item.kind == core::XRecordObject::Item::Kind::kString &&
                    item.text == objects::kTransplantProductMagic) {
                    replace_mode = true;
                    break;
                }
            }
        }
        if (replace_mode) {
            const std::uint64_t old_chain_root = tgt_table->BlockHeaderHandle();
            if (old_chain_root == 0)
                return "射程外：认册命中（上次移植产物）但靶表显示块头解不出 ⇒ 拆旧无从下手。";

            std::function<void(std::uint64_t)> demolish = [&](std::uint64_t h) {
                if (h == 0 || plan->demolish_handles.count(h) != 0) return;
                const auto fit = std::find_if(
                    target_frames.begin(), target_frames.end(),
                    [&](const core::objects::ObjectFrame& f) { return f.Handle() == h; });
                if (fit == target_frames.end()) return;
                plan->demolish_handles.insert(h);
                if (fit->TypeCode() == 0x31) plan->demolish_block_headers.push_back(h);

                std::set<std::uint64_t> members;
                for (const auto& t : target_doc.TableObjects()) {
                    if (t == nullptr || t->HandleId() != h) continue;
                    const auto* bh_rec = dynamic_cast<const core::BlockHeaderObject*>(t.get());
                    if (bh_rec != nullptr && bh_rec->OwnedResolved())
                        members.insert(bh_rec->OwnedHandles().begin(),
                                       bh_rec->OwnedHandles().end());
                    break;
                }
                const auto record_member = [&](const core::Entity& e) {
                    if (e.OwnerHandle() == h) members.insert(e.HandleId());
                };
                for (const auto& e : target_doc.Entities())
                    if (e != nullptr) record_member(*e);
                for (const auto& e : target_doc.StructuralMarkers())
                    if (e != nullptr) record_member(*e);
                for (const auto& e : target_doc.CompanionObjects())
                    if (e != nullptr) record_member(*e);
                for (const auto& t : target_doc.TableObjects())
                    if (t != nullptr && t->OwnerHandle() == h) members.insert(t->HandleId());
                for (const std::uint64_t mh : members) {

                    for (const auto& e : target_doc.Entities()) {
                        if (e == nullptr || e->HandleId() != mh) continue;
                        const auto* ins = dynamic_cast<const core::Insert*>(e.get());
                        if (ins != nullptr) demolish(ins->BlockHandle());
                    }
                    if (plan->demolish_handles.count(mh) == 0) {
                        demolish(mh);
                        if (plan->demolish_handles.count(mh) == 0)
                            plan->demolish_handles.insert(mh);
                    }
                }

                const std::vector<std::uint8_t> frame_bytes(
                    target_objects.begin() + static_cast<std::ptrdiff_t>(fit->MsStart()),
                    target_objects.begin() + static_cast<std::ptrdiff_t>(fit->BodyEnd()) + 2);
                std::vector<core::objects::FrameRefRecord> refs;
                std::string refs_why;
                if (objects::TryListFrameRefs(frame_bytes, target_version, &refs, &refs_why)) {
                    for (const auto& r : refs)
                        if (r.code == 360 && r.resolved != 0) demolish(r.resolved);
                }
            };
            demolish(old_chain_root);
        }
    }

    std::vector<std::pair<std::uint64_t, std::uint64_t>> pairs{
        {don.table, tgt.table}, {don.content, tgt.content}, {don.geometry, tgt.geometry}};

    std::set<std::uint64_t> block_handles;
    std::set<std::uint64_t> chain_dst;
    bool rebase = false;
    const std::uint64_t don_block = don_table->BlockHeaderHandle();
    if (don_block != 0) {
        block_handles.insert(don_block);
        const auto record_member = [&](const core::Entity& e) -> std::string {
            if (e.OwnerHandle() != don_block) return "";
            block_handles.insert(e.HandleId());
            return "";
        };
        for (const auto& e : donor_doc.Entities()) {
            if (e != nullptr) {
                const std::string why = record_member(*e);
                if (!why.empty()) return "射程外：" + why;
            }
        }
        for (const auto& e : donor_doc.StructuralMarkers()) {
            if (e != nullptr) {
                const std::string why = record_member(*e);
                if (!why.empty()) return "射程外：" + why;
            }
        }

        for (const auto& t : donor_doc.TableObjects()) {
            if (t == nullptr || t->HandleId() != don_block) continue;
            const std::uint64_t don_ctrl = t->OwnerHandle();
            if (don_ctrl != 0 && don_ctrl != target_block_control_handle)
                pairs.emplace_back(don_ctrl, target_block_control_handle);
            break;
        }

        std::map<std::uint64_t, std::string> don_style_name;
        std::map<std::string, std::uint64_t> tgt_style_by_name;
        const auto collect_styles = [&](const core::Document& d,
                                        std::map<std::uint64_t, std::string>* by_handle,
                                        std::map<std::string, std::uint64_t>* by_name) {
            for (const auto& t : d.TableObjects()) {
                if (t == nullptr) continue;
                const auto* s = dynamic_cast<const core::StyleRecordObject*>(t.get());
                if (s == nullptr) continue;
                by_handle->emplace(s->HandleId(), s->Name());
                by_name->emplace(s->Name(), s->HandleId());
            }
        };
        std::map<std::uint64_t, std::string> tgt_style_name;
        collect_styles(donor_doc, &don_style_name, &tgt_style_by_name);
        collect_styles(target_doc, &tgt_style_name, &tgt_style_by_name);
        for (const auto mh : block_handles) {
            if (mh == don_block) continue;
            const auto fit = donor_frames.find(mh);
            if (fit == donor_frames.end()) continue;
            std::vector<objects::FrameRefRecord> refs;
            std::string rwhy;
            if (!objects::TryListFrameRefs(fit->second, donor_version, &refs, &rwhy)) continue;
            for (const auto& r : refs) {
                if (r.code != 5 || r.resolved == 0) continue;
                const auto sit = don_style_name.find(r.resolved);
                if (sit == don_style_name.end()) continue;
                const auto tit = tgt_style_by_name.find(sit->second);
                if (tit == tgt_style_by_name.end()) continue;
                pairs.emplace_back(r.resolved, tit->second);
            }
        }

        for (const auto& mh : block_handles) {
            if (mh <= max_handle) rebase = true;
        }
        std::uint64_t fresh = max_handle;
        for (const auto& mh : block_handles) {
            std::uint64_t dst = mh;
            if (rebase) {
                ++fresh;
                dst = fresh;
                pairs.emplace_back(mh, dst);
            }
            plan->added_types[dst] = donor_frame_types[mh];
            if (mh == don_block) plan->block_register.push_back(dst);
            chain_dst.insert(dst);
            faces.emplace_back(mh, dst);
        }
    }
    const auto in_target = [&](std::uint64_t h) {
        return h != 0 && std::any_of(target_frames.begin(), target_frames.end(),
                                     [&](const core::objects::ObjectFrame& f) {
                                         return f.Handle() == h;
                                     });
    };
    const std::array<std::pair<std::uint64_t, std::uint64_t>, 2> furniture{
        std::make_pair(don_table->OwnerHandle(), tgt_table->OwnerHandle()),
        std::make_pair(don_table->LayerHandle(), tgt_table->LayerHandle())};
    for (std::size_t i = 0; i < furniture.size(); ++i) {
        const auto [src_h, dst_h] = furniture[i];
        const char* role = i == 0 ? "宿主块" : "图层";
        if (src_h == dst_h || src_h == 0) continue;
        if (in_target(src_h)) continue;
        if (dst_h == 0) {
            const int tgt_mode = tgt_table->Properties().EntMode();
            const int don_mode = don_table->Properties().EntMode();
            if (i == 0 && (tgt_mode != 0 || don_mode != 0))
                return "射程外：两侧" + std::string(role) + "引用不同且靶侧解不出（参照 " +
                       Hex(src_h) + "）⇒ 两侧帧形不同（entmode 本图 " + std::to_string(tgt_mode) +
                       " / 参照 " + std::to_string(don_mode) +
                       "，公共槽只在 entmode=0 时含 owner 那一枚）⇒ 家具随靶重映射无落点，宁不移。";
            return "射程外：两侧" + std::string(role) + "引用不同且靶侧为空（参照 " + Hex(src_h) +
                   "）⇒ 0 没有落点，家具随靶重映射不成立。";
        }
        pairs.emplace_back(src_h, dst_h);
    }

    const auto& tgt_link = tgt_table->Companion();
    const auto& don_link = don_table->Companion();
    if (!don_link.bound || !tgt_link.bound)
        return "射程外：两侧伴生链未闭合（531/532 与 ACAD_XREC_ROUNDTRIP 的 XRECORD 不能唯一"
               "配对：参照 " +
               (don_link.bound ? "bound" : don_link.fail_reason) + " / 本图 " +
               (tgt_link.bound ? "bound" : tgt_link.fail_reason) +
               "）⇒ 移植后 owner 无法落回目标 XRECORD，宁不移。";
    const std::uint64_t don_xdic = don_table->XdicHandle();
    const std::uint64_t tgt_xdic = tgt_table->XdicHandle();
    if (don_xdic == 0 || tgt_xdic == 0)
        return "射程外：两侧 xdic 字典解不出（参照 " + Hex(don_xdic) + " / 本图 " +
               Hex(tgt_xdic) + "）⇒ 531/532 的 owner 没有落点。";
    pairs.emplace_back(don_xdic, tgt_xdic);
    pairs.emplace_back(don_link.xrecord_handle, tgt_link.xrecord_handle);

    objects::HandleRekeyMap map;
    for (const auto& [src, dst] : pairs) {
        if (src == dst) continue;
        if (src == 0 || dst == 0)
            return "射程外：映射项 " + Hex(src) + " → " + Hex(dst) +
                   " 含空句柄 ⇒ 伴生链有缺口，宁不移。";
        const auto it = map.find(src);
        if (it != map.end() && it->second != dst)
            return "射程外：参照句柄 " + Hex(src) + " 同时被要求映射到 " + Hex(it->second) +
                   " 与 " + Hex(dst) + "（两把尺打架，不做模糊替换）⇒ 请换参照表或换目标表。";
        map.emplace(src, dst);
    }

    if (!core_op.tolerate_dangling_content) {
        std::map<std::uint64_t, core::EntityType> donor_types;
        const auto index_types = [&](const std::vector<std::unique_ptr<core::Entity>>& list) {
            for (const auto& e : list)
                if (e != nullptr) donor_types.emplace(e->HandleId(), e->Type());
        };
        index_types(donor_doc.Entities());
        index_types(donor_doc.CompanionObjects());
        index_types(donor_doc.TableObjects());
        for (const std::uint64_t face : {don.table, don.content, don.geometry}) {
            const auto fit = donor_frames.find(face);
            if (fit == donor_frames.end()) continue;
            std::vector<objects::FrameRefRecord> refs;
            std::string why;
            if (!objects::TryListFrameRefs(fit->second, donor_version, &refs, &why))
                return "射程外：参照面 h=" + Hex(face) + " 的帧解不闭合（" + why +
                       "）⇒ 无法确认私有引用有无落点。";
            for (const auto& r : refs) {
                if (r.resolved == 0 || map.count(r.resolved) != 0) continue;
                const auto tit = donor_types.find(r.resolved);
                if (tit == donor_types.end()) continue;
                if (tit->second == core::EntityType::kDictionary ||
                    tit->second == core::EntityType::kXRecord)
                    return "射程外：参照面 h=" + Hex(face) + " 的引用（code=" +
                           std::to_string(r.code) + " v=" + Hex(r.value) + "）落在供体私有 " +
                           (tit->second == core::EntityType::kDictionary ? "DICTIONARY"
                                                                        : "XRECORD") +
                           " " + Hex(r.resolved) +
                           " 上，且不在映射表 ⇒ 移植后会悬空或错指别的伴生链，宁不移。";
            }
        }
    }

    if (core_op.flatten_decor) {
        const std::set<objects::TableMergeRect> preserve(core_op.preserve_merges.begin(),
                                                         core_op.preserve_merges.end());
        const std::set<objects::TableMergeRect>* preserve_ptr =
            core_op.preserve_merges.empty() ? nullptr : &preserve;

        {
            objects::TableDecorCapture cap;
            cap.columns = don_table->Columns();
            cap.cells.reserve(don_table->Cells().size());
            for (const auto& c : don_table->Cells()) {
                objects::TableDecorCell dc;
                dc.is_merged_bit = c.is_merged_bit;
                dc.merged_width_bit = c.merged_width_bit;
                dc.merged_height_bit = c.merged_height_bit;
                dc.bg_fill_none_bit = c.bg_fill_none_bit;
                dc.alignment_bit = c.alignment_bit;
                dc.text_height_bit = c.text_height_bit;
                dc.has_bg_color = c.has_bg_color;
                dc.is_merged_value = c.is_merged_value;
                dc.merged_width = c.merged_width;
                dc.merged_height = c.merged_height;
                dc.has_bg_fill_none = c.has_bg_fill_none;
                dc.bg_fill_none = c.bg_fill_none;
                dc.alignment = c.alignment;
                dc.text_height = c.text_height;
                cap.cells.push_back(dc);
            }
            const auto& so = don_table->StyleOverride();
            if (so.has_value()) {
                cap.title_suppressed = so->has_title_suppressed && so->title_suppressed;
                cap.title_row_alignment =
                    so->has_title_row_alignment ? so->title_row_alignment : 0;
                cap.header_row_alignment =
                    so->has_header_row_alignment ? so->header_row_alignment : 0;
                cap.data_row_alignment = so->has_data_row_alignment ? so->data_row_alignment : 0;
            }
            const auto fit = donor_frames.find(don.table);
            const auto sit = frame_start_bits.find(don.table);
            if (fit == donor_frames.end() || sit == frame_start_bits.end())
                return "射程外：抹平装饰位要参照侧 530 h=" + Hex(don.table) +
                       " 的帧字节与帧起位，切帧名册里给不出 ⇒ 本手前提失效，宁不抹。";
            std::vector<std::uint8_t> flat;
            std::string flat_why;
            if (!objects::TryFlattenTableDecor(fit->second, sit->second, cap, preserve_ptr,
                                               core_op.flatten_cell_text, &flat, &flat_why))
                return "射程外：装饰位抹平放弃（参照 h=" + Hex(don.table) + "）：" + flat_why;
            fit->second = std::move(flat);
        }

        {
            const core::TableContent* content = nullptr;
            for (const auto& e : donor_doc.CompanionObjects()) {
                if (e != nullptr && e->HandleId() == don.content) {
                    content = dynamic_cast<const core::TableContent*>(e.get());
                    break;
                }
            }
            const auto fit = donor_frames.find(don.content);
            const auto sit = frame_start_bits.find(don.content);
            if (content == nullptr || fit == donor_frames.end() || sit == frame_start_bits.end())
                return "射程外：抹平合并台账要参照侧 531 h=" + Hex(don.content) +
                       " 的帧字节、块界锚与实体投影，切帧名册/投影里给不出 ⇒ 宁不抹。";
            if (!content->HasMergedBlockAnchors())
                return "射程外：参照侧 531 h=" + Hex(don.content) +
                       " 未捕合并矩形块界（本手只捕薄形 pre-R2007）⇒ 宁不抹。";
            std::vector<objects::TableMergeRect> merged;
            merged.reserve(content->MergedCells().size());
            for (const auto& m : content->MergedCells())
                merged.push_back({m.top, m.left, m.bottom, m.right});
            std::vector<std::uint8_t> flat;
            std::string flat_why;
            if (!objects::TryFlattenTableContent(fit->second, sit->second, merged,
                                                 content->MergedBlockStartBit(),
                                                 content->MergedBlockEndBit(), preserve_ptr,
                                                 &flat, &flat_why))
                return "射程外：531 合并台账抹平放弃（参照 h=" + Hex(don.content) + "）：" +
                       flat_why;
            fit->second = std::move(flat);
        }
    }

    std::map<std::uint64_t, std::vector<std::uint8_t>> moved;
    std::map<std::uint64_t, std::int16_t> target_types;
    for (const auto& f : target_frames) target_types.emplace(f.Handle(), f.TypeCode());
    for (const auto& [src_h, dst_h] : faces) {
        const auto fit = donor_frames.find(src_h);
        if (fit == donor_frames.end())
            return "射程外：参照图里 h=" + Hex(src_h) +
                   " 没切到帧 ⇒ 本手前提失效（切帧与走查不一致）。";
        const std::vector<std::uint8_t>& frame = fit->second;
        std::vector<std::uint8_t> rekeyed;
        int touched = 0;
        std::string why;
        if (!objects::TryRekeyFrame(frame, target_version, map, true, &rekeyed,
                                    &touched, &why)) {

            if (!objects::TryRelayoutFrame(frame, target_version, map, true,
                                           nullptr, &rekeyed, &touched, &why))
                return "射程外：预演重键放弃（参照 h=" + Hex(src_h) + " → h=" + Hex(dst_h) +
                       "）：" + why + " ⇒ 宁不带源图句柄出图。";
        }

        const auto tit = target_types.find(dst_h);
        if (tit != target_types.end() && tit->second != 0) {
            if (!objects::TryRewriteFrameType(rekeyed, target_version, tit->second, &rekeyed,
                                              &why))
                return "射程外：参照帧 h=" + Hex(src_h) + " → 靶 h=" + Hex(dst_h) +
                       " 的帧类号改写放弃：" + why +
                       " ⇒ 产物会顶着供体的类号被靶图按自己的 CLASSES 表解成别的类，宁不移。";
        }

        std::vector<objects::FrameRefRecord> before;
        std::vector<objects::FrameRefRecord> after;
        if (!objects::TryListFrameRefs(frame, target_version, &before, &why))
            return "自检不合：参照面 h=" + Hex(src_h) + " 的句柄流解不闭合（" + why + "）⇒ 拒。";
        if (!objects::TryListFrameRefs(rekeyed, target_version, &after, &why))
            return "自检不合：重键后 h=" + Hex(dst_h) + " 的句柄流解不闭合（" + why + "）⇒ 拒。";
        if (before.size() != after.size())
            return "自检不合：h=" + Hex(dst_h) + " 重键前后引用枚数 " +
                   std::to_string(before.size()) + " → " + std::to_string(after.size()) +
                   " 不同，拒。";
        std::uint64_t own = 0;
        if (!objects::TryReadFrameOwnHandle(rekeyed, target_version, &own, &why))
            return "自检不合：h=" + Hex(dst_h) + " 帧内自句柄读不出（" + why + "）⇒ 拒。";
        if (own != dst_h)
            return "自检不合：h=" + Hex(dst_h) + " 帧内自句柄读作 " + Hex(own) +
                   " ≠ 映射句柄（参照号 " + Hex(src_h) + " 没重键）⇒ 拒。";
        for (std::size_t i = 0; i < before.size(); ++i) {
            std::uint64_t want = before[i].resolved;
            const auto mit = map.find(want);
            if (mit != map.end()) want = mit->second;
            if (after[i].resolved != want)
                return "自检不合：h=" + Hex(dst_h) + " 第 " + std::to_string(i + 1) +
                       " 枚引用（code=" + std::to_string(before[i].code) + " v=" +
                       Hex(before[i].value) + "，参照解 " + Hex(before[i].resolved) +
                       "）平移后解作 " + Hex(after[i].resolved) + "、期望 " + Hex(want) +
                       " ⇒ 帧内引用没有整体平移，拒。";
            if (!core_op.tolerate_dangling_content && after[i].resolved != 0 &&
                IsRelativeCode(before[i].code) && !in_target(after[i].resolved))
                return "自检不合：h=" + Hex(dst_h) + " 的相对引用（code=" +
                       std::to_string(before[i].code) + "）落到 " + Hex(after[i].resolved) +
                       "，目标图里没有这枚对象 ⇒ 悬空，拒（历史出图链请显式给 "
                       "tolerateDanglingContent=true）。";
        }
        moved.emplace(dst_h, std::move(rekeyed));
    }

    for (const std::uint64_t h : {tgt.table, tgt.content, tgt.geometry}) {
        if (value_edit_handles.count(h) != 0)
            return "射程外：h=" + Hex(h) + " 本单已登记值级刀（值级改写与整帧移植逐帧互斥）"
                   "⇒ 请分两单。";
        if (pending_delete.count(h) != 0)
            return "射程外：h=" + Hex(h) + " 本单已登记 delete（与整帧移植逐帧互斥）⇒ 请分两单。";
        if (layer_edit_handles.count(h) != 0)
            return "射程外：h=" + Hex(h) + " 本单已登记层刀（与整帧移植逐帧互斥）⇒ 请分两单。";
        if (already_transplanted.count(h) != 0)
            return "射程外：h=" + Hex(h) + " 本单已登记一枚整帧移植（同句柄二次登记 = 后一枚"
                   "顶掉前一枚）。";
    }

    for (auto& [h, bytes] : moved) {
        if (chain_dst.count(h) != 0) {

            plan->block_frames.emplace(h, std::move(bytes));
        } else {
            plan->frames.emplace(h, std::move(bytes));
        }
    }
    plan->faces = {
        {tgt.table, don.table, core_op.table_rows, core_op.table_cols, true},
        {tgt.content, don.content, core_op.table_rows, core_op.table_cols, false},
        {tgt.geometry, don.geometry, core_op.table_rows, core_op.table_cols, false},
    };

    if (!replace_mode) {
        const auto xit = std::find_if(
            target_frames.begin(), target_frames.end(),
            [&](const core::objects::ObjectFrame& f) {
                return f.Handle() == tgt_link.xrecord_handle;
            });
        if (xit == target_frames.end())
            return "射程外：靶表伴生 XRECORD h=" + Hex(tgt_link.xrecord_handle) +
                   " 不在本图对象流 ⇒ 出处标记无处落。";
        std::vector<std::uint8_t> marked;
        std::string mark_why;
        if (!objects::AppendXRecordStringItem(
                target_objects, xit->MsStart(),
                static_cast<std::uint64_t>(xit->BodyEnd()) + 2, target_version, 1,
                objects::kTransplantProductMagic, &marked, &mark_why))
            return "射程外：出处标记补写放弃（" + mark_why + "）⇒ 宁不移。";
        plan->frames[tgt_link.xrecord_handle] = std::move(marked);
    }
    return {};
}

std::string PlanTransplants(
    const core::Document& host_doc, const std::vector<std::uint8_t>& host_objects,
    const std::vector<core::objects::ObjectFrame>& frames, DwgVersion version,
    const std::vector<EditOp>& ops, const std::set<std::uint64_t>& value_edit_handles,
    const std::set<std::uint64_t>& pending_delete,
    const std::set<std::uint64_t>& layer_edit_handles, std::uint64_t max_handle,
    std::uint64_t target_block_control_handle, std::vector<OpOutcome>* outcomes,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* frames_out,
    TransplantPlan* plan) {
    std::set<std::uint64_t> already;
    for (std::size_t i = 0; i < ops.size(); ++i) {
        if (ops[i].kind != EditOp::Kind::kTransplantTable) continue;
        if ((*outcomes)[i].status != OpOutcome::Status::kApplied) continue;
        TransplantPlan one;
        const std::string why =
            PlanTransplantTable(host_doc, host_objects, frames, version, ops[i],
                                value_edit_handles, pending_delete, layer_edit_handles,
                                already, max_handle, target_block_control_handle, &one);
        if (!why.empty()) {
            auto& o = (*outcomes)[i];
            o.status = OpOutcome::Status::kRejected;
            o.applied = false;
            o.handle = ops[i].target;
            o.reason = why;
            continue;
        }
        for (const auto& f : one.faces) already.insert(f.dst);
        frames_out->insert(one.frames.begin(), one.frames.end());
        plan->block_register.insert(plan->block_register.end(),
                                    one.block_register.begin(), one.block_register.end());
        plan->faces.insert(plan->faces.end(), one.faces.begin(), one.faces.end());

        plan->block_frames.insert(one.block_frames.begin(), one.block_frames.end());
        plan->added_types.insert(one.added_types.begin(), one.added_types.end());
        plan->demolish_handles.insert(one.demolish_handles.begin(),
                                      one.demolish_handles.end());
        plan->demolish_block_headers.insert(
            plan->demolish_block_headers.end(), one.demolish_block_headers.begin(),
            one.demolish_block_headers.end());
    }
    for (const auto& o : *outcomes) {
        if (o.status == OpOutcome::Status::kRejected) {
            return "操作单被拒（第 " + std::to_string(o.index + 1) + " 枚 " + o.op_name +
                   "：" + o.reason + "）；整单未落盘";
        }
    }
    return {};
}

std::string VerifyTransplantProduct(const core::Document& product_doc,
                                    const TransplantPlan& plan) {
    std::vector<std::string> miss;
    std::set<std::uint64_t> face_handles;
    for (const auto& f : plan.faces) face_handles.insert(f.dst);
    for (const auto& face : plan.faces) {

        if (face.is_table) {
            const core::Table* table = FindTable(product_doc, face.dst);
            if (table == nullptr) {
                miss.push_back("h=" + Hex(face.dst) + " 产物回读不到 530 表实体");
            } else {
                if (table->Rows() != face.rows || table->Columns() != face.cols)
                    miss.push_back("h=" + Hex(face.dst) + " 产物 " +
                                   std::to_string(table->Rows()) + "×" +
                                   std::to_string(table->Columns()) + " ≠ 登记 " +
                                   std::to_string(face.rows) + "×" + std::to_string(face.cols));

                const auto& link = table->Companion();
                if (!link.bound) {
                    miss.push_back("h=" + Hex(face.dst) + " 产物伴生链未闭合（" +
                                   link.fail_reason + "：" + link.fail_detail + "）");
                } else if (face_handles.count(link.content_handle) == 0 ||
                           face_handles.count(link.geometry_handle) == 0) {
                    miss.push_back("h=" + Hex(face.dst) + " 产物伴生面 " +
                                   Hex(link.content_handle) + "/" + Hex(link.geometry_handle) +
                                   " 不在本单移植面里 ⇒ 531/532 与 530 的认领关系断了");
                }
            }
        } else {
            int r = 0;
            int c = 0;
            if (!CompanionGrid(product_doc, face.dst, &r, &c)) {
                miss.push_back("h=" + Hex(face.dst) + " 产物回读不到伴生面记录");
            } else if (r != face.rows || c != face.cols) {
                miss.push_back("h=" + Hex(face.dst) + " 产物 " + std::to_string(r) + "×" +
                               std::to_string(c) + " ≠ 登记 " + std::to_string(face.rows) + "×" +
                               std::to_string(face.cols));
            }
        }

        if (face.donor != face.dst) {
            bool present = FindTable(product_doc, face.donor) != nullptr;
            if (!present) {
                int r = 0;
                int c = 0;
                present = CompanionGrid(product_doc, face.donor, &r, &c);
            }
            if (present)
                miss.push_back("参照号 " + Hex(face.donor) +
                               " 仍以独立记录出现在产物里 ⇒ 移植帧把源 own 也带了出来");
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

}
