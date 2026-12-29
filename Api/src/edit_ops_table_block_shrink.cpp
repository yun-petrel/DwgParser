#include "edit_ops_table_block_shrink.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>
#include <vector>

#include "dwg/core/model/entities/line.hpp"
#include "dwg/core/model/entities/mtext.hpp"
#include "dwg/core/model/entities/table.hpp"
#include "dwg/core/model/entities/text.hpp"
#include "dwg/core/objects/line_geometry_codec.hpp"
#include "dwg/core/objects/mtext_geometry_codec.hpp"
#include "dwg/core/objects/text_geometry_codec.hpp"
#include "edit_ops_table_shared.hpp"

namespace dwg::api::edit_ops_detail {
namespace {

namespace core = dwg::core;

constexpr double kEps = 1e-7;

bool MovableKind(core::EntityType t) noexcept {
    return t == core::EntityType::kLine || t == core::EntityType::kMText ||
           t == core::EntityType::kText || t == core::EntityType::kAttrib ||
           t == core::EntityType::kAttDef;
}

double RowKey(double y) noexcept { return -y; }

std::string Hex64s(std::uint64_t v) {
    static const char* kD = "0123456789ABCDEF";
    std::string s;
    do {
        s.insert(s.begin(), kD[v & 0xF]);
        v >>= 4;
    } while (v != 0);
    return "0x" + s;
}

struct MemberVerdict {
    enum class Kind { kKeep, kDrop, kMove };
    Kind kind = Kind::kKeep;

    double new_key_start = 0.0;
    double new_key_end = 0.0;
};

double MapKey(double k, double win_lo, double win_hi) {
    if (k <= win_lo + kEps) return k;
    if (k >= win_hi - kEps) return k - (win_hi - win_lo);
    return win_lo;
}

struct SyncPlan {
    bool insert = false;
    double cut = 0.0;
    double band = 0.0;
    double shift = 0.0;
    double win_lo = 0.0;
    double win_hi = 0.0;
};

bool TextKeyY(const core::Entity& e, double* y) {
    if (const auto* t = dynamic_cast<const core::Text*>(&e)) {
        *y = t->Insertion().y;
        return true;
    }
    if (const auto* m = dynamic_cast<const core::MText*>(&e)) {
        *y = m->Insertion().y;
        return true;
    }
    return false;
}

}

std::string PlanTableRowShrinkBlockSyncs(
    const core::Document& doc, core::DwgVersion version,
    const std::vector<TableRowShrinkRecord>& records,
    const std::map<std::uint64_t, std::size_t>& frame_by_handle,
    const std::vector<core::objects::ObjectFrame>& frames,
    const std::vector<std::uint8_t>& objects,
    const std::set<std::uint64_t>& pending_delete,
    core::objects::GeometryEditMap* edit_map,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* value_frames,
    std::vector<ValueShift>* value_shifts,
    std::set<std::uint64_t>* planned_drops,
    ChainRelinkPlan* chain_relink) {
    for (const auto& rec : records) {
        const core::Table* table = FindTable(doc, rec.table_handle);
        if (table == nullptr) {
            return "行数刀块面联动失败：" + Hex64s(rec.table_handle) +
                   " 530 表实体回读不到（预判面账不合）";
        }
        const std::uint64_t block = table->BlockHeaderHandle();
        if (block == 0) continue;
        const auto hit = frame_by_handle.find(block);
        if (hit == frame_by_handle.end() || hit->second >= frames.size()) {

            continue;
        }

        struct Member {
            std::uint64_t handle = 0;
            core::EntityType type = core::EntityType::kLine;
            const core::Entity* entity = nullptr;
        };
        std::vector<Member> members;
        for (const auto& e : doc.Entities()) {
            if (e == nullptr || e->OwnerHandle() != block) continue;
            if (!MovableKind(e->Type())) continue;
            members.push_back({e->HandleId(), e->Type(), e.get()});
        }

        std::vector<double> bounds;
        for (const auto& m : members) {
            if (m.type != core::EntityType::kLine) continue;
            const auto* l = dynamic_cast<const core::Line*>(m.entity);
            if (l == nullptr) continue;
            const auto& s = l->Start();
            const auto& t = l->End();
            if (std::fabs(s.y - t.y) > kEps) continue;
            if (std::fabs(s.x - t.x) <= kEps) continue;
            bounds.push_back(RowKey(s.y));
        }
        std::sort(bounds.begin(), bounds.end());
        bounds.erase(std::unique(bounds.begin(), bounds.end(),
                                 [](double a, double b) {
                                     return std::fabs(a - b) <= kEps;
                                 }),
                     bounds.end());
        if (static_cast<int>(bounds.size()) != rec.orig_rows + 1) {
            return "行数刀块面联动失败：" + Hex64s(rec.table_handle) + " 显示块边界枚数 " +
                   std::to_string(bounds.size()) + " ≠ 模型行数+1（" +
                   std::to_string(rec.orig_rows + 1) + "）——非标准网格或装饰未抹平"
                   "（C# 同款停闸），宁不改";
        }

        const double win_lo = bounds[static_cast<std::size_t>(rec.target_rows)];
        const double win_hi = bounds[static_cast<std::size_t>(rec.orig_rows)];
        if (win_hi - win_lo <= kEps) {
            return "行数刀块面联动失败：" + Hex64s(rec.table_handle) +
                   " 摘除窗高非正（行高全零？），宁不改";
        }

        std::vector<std::uint64_t> drops;
        struct MovePlan {
            std::uint64_t handle = 0;
            double new_key_start = 0.0;
            double new_key_end = 0.0;
        };
        std::vector<MovePlan> moves;
        for (const auto& m : members) {
            if (m.type == core::EntityType::kLine) {
                const auto* l = dynamic_cast<const core::Line*>(m.entity);
                if (l == nullptr) continue;
                const auto& s = l->Start();
                const auto& t = l->End();
                const bool perp = std::fabs(s.y - t.y) <= kEps;
                const bool degenerate =
                    std::fabs(s.x - t.x) <= kEps && std::fabs(s.y - t.y) <= kEps;
                if (degenerate) continue;
                if (perp) {
                    const double k0 = RowKey(s.y);
                    if (k0 > win_lo + kEps && k0 <= win_hi + kEps) {
                        drops.push_back(m.handle);
                    }
                    continue;
                }

                const double k0 = RowKey(s.y);
                const double k1 = RowKey(t.y);
                const double m0 = MapKey(k0, win_lo, win_hi);
                const double m1 = MapKey(k1, win_lo, win_hi);
                if (std::fabs(m0 - m1) <= kEps && std::fabs(s.x - t.x) <= kEps) {
                    drops.push_back(m.handle);
                    continue;
                }
                if (std::fabs(m0 - k0) > kEps || std::fabs(m1 - k1) > kEps) {
                    moves.push_back({m.handle, m0, m1});
                }
                continue;
            }

            double k0 = 0.0;
            bool has_pos = false;
            double align_k0 = 0.0;
            bool has_align = false;
            if (m.type == core::EntityType::kText || m.type == core::EntityType::kAttrib ||
                m.type == core::EntityType::kAttDef) {
                const auto* t = dynamic_cast<const core::Text*>(m.entity);
                if (t == nullptr) continue;
                k0 = RowKey(t->Insertion().y);
                has_pos = true;
                align_k0 = RowKey(t->AlignmentPoint().y);
                has_align = std::fabs(t->AlignmentPoint().x - t->Insertion().x) > kEps ||
                            std::fabs(t->AlignmentPoint().y - t->Insertion().y) > kEps;
            } else if (m.type == core::EntityType::kMText) {
                const auto* mt = dynamic_cast<const core::MText*>(m.entity);
                if (mt == nullptr) continue;
                k0 = RowKey(mt->Insertion().y);
                has_pos = true;
            }
            if (!has_pos) continue;
            if (k0 > win_lo + kEps && k0 < win_hi - kEps) {
                drops.push_back(m.handle);
                continue;
            }
            (void)align_k0;
            (void)has_align;

            if (std::fabs(MapKey(k0, win_lo, win_hi) - k0) > kEps) {
                return "行数刀块面联动失败：" + Hex64s(rec.table_handle) + " 块内文字 " +
                       Hex64s(m.handle) + " 落在摘除窗沿（Map 有位移）——一般形位移腿"
                       "未接，宁不改";
            }
        }
        if (drops.empty() && moves.empty()) continue;

        for (const auto& mv : moves) {
            if (edit_map->count(mv.handle) != 0 || value_frames->count(mv.handle) != 0 ||
                pending_delete.count(mv.handle) != 0) {
                return "行数刀块面联动失败：显示块成员 " + Hex64s(mv.handle) +
                       " 与本单值级刀/删除刀同柄 ⇒ 逐帧互斥，须分单";
            }
        }
        for (const std::uint64_t h : drops) {
            if (pending_delete.count(h) != 0 || planned_drops->count(h) != 0) {
                return "行数刀块面联动失败：显示块成员 " + Hex64s(h) +
                       " 已在本单删除账 ⇒ 逐帧互斥，须分单";
            }
        }

        for (const std::uint64_t h : drops) planned_drops->insert(h);
        const auto& header_frame = frames[hit->second];
        if (version == core::DwgVersion::kAc1015) {

            if (chain_relink == nullptr) {
                return "行数刀块面联动失败：AC1015 链形腿缺重链账（内部编排错误）";
            }
            std::string chain_why;
            auto head = core::objects::TryReadBlockChainHead(objects, header_frame,
                                                             version, &chain_why);
            if (!head.has_value()) {
                return "行数刀块面联动失败：AC1015 块头链头解不开（" + chain_why + "）";
            }

            const auto in_registry = [&](std::uint64_t h) {
                return frame_by_handle.find(h) != frame_by_handle.end();
            };
            if (!in_registry(head->first_entity) || !in_registry(head->last_entity)) {
                return "行数刀块面联动失败：AC1015 链头端点不在册（first 0x" +
                       Hex64s(head->first_entity) + " / last 0x" +
                       Hex64s(head->last_entity) + "）⇒ 链形账不合，宁不改";
            }

            std::set<std::uint64_t> member_handles;
            for (const auto& m : members) member_handles.insert(m.handle);

            std::set<std::uint64_t> owned_handles;
            for (const auto& e : doc.Entities()) {
                if (e != nullptr && e->OwnerHandle() == block) {
                    owned_handles.insert(e->HandleId());
                }
            }
            if (owned_handles.count(head->first_entity) == 0 ||
                owned_handles.count(head->last_entity) == 0) {
                return "行数刀块面联动失败：AC1015 链头端点不是显示块成员"
                       "（owner 视图交叉核对不合），宁不改";
            }
            const std::set<std::uint64_t> drop_set(drops.begin(), drops.end());
            if (drop_set.size() >= member_handles.size()) {
                return "行数刀块面联动失败：AC1015 弃枚掏空显示块（链形无从重组），宁不改";
            }

            const auto step = [&](std::uint64_t from, bool forward,
                                  std::uint64_t* out) {
                std::set<std::uint64_t> visited;
                std::uint64_t cur = from;
                while (visited.insert(cur).second) {
                    const auto fit = frame_by_handle.find(cur);
                    if (fit == frame_by_handle.end()) return false;
                    auto links = core::objects::TryReadEntityChainLinks(
                        objects, frames[fit->second], version, nullptr);
                    if (!links.has_value() || !links->has_links) return false;
                    const std::uint64_t nxt =
                        forward ? links->next_entity : links->prev_entity;
                    if (nxt == 0 || drop_set.count(nxt) == 0) {
                        *out = nxt;
                        return nxt != 0;
                    }
                    cur = nxt;
                }
                return false;
            };

            std::uint64_t new_first = head->first_entity;
            if (drop_set.count(new_first) != 0) {
                std::uint64_t to = 0;
                if (!step(new_first, true, &to) || !in_registry(to) ||
                    owned_handles.count(to) == 0) {
                    return "行数刀块面联动失败：AC1015 链头被摘且后继不可达"
                           "（链形无从重组），宁不改";
                }
                new_first = to;
            }
            std::uint64_t new_last = head->last_entity;
            if (drop_set.count(new_last) != 0) {
                std::uint64_t to = 0;
                if (!step(new_last, false, &to) || !in_registry(to) ||
                    owned_handles.count(to) == 0) {
                    return "行数刀块面联动失败：AC1015 链尾被摘且前驱不可达"
                           "（链形无从重组），宁不改";
                }
                new_last = to;
            }

            for (const auto& f : frames) {
                if (f.Handle() == block || drop_set.count(f.Handle()) != 0) continue;
                auto links = core::objects::TryReadEntityChainLinks(objects, f, version,
                                                                    nullptr);
                if (!links.has_value() || !links->has_links) continue;
                ChainRelink rl;
                rl.handle = f.Handle();
                if (links->prev_entity != 0 && drop_set.count(links->prev_entity) != 0) {
                    std::uint64_t to = 0;
                    if (step(links->prev_entity, false, &to) && in_registry(to)) {
                        rl.has_prev = true;
                        rl.new_prev = to;
                    } else {
                        rl.has_prev = true;
                        rl.new_prev = 0;
                    }
                }
                if (links->next_entity != 0 && drop_set.count(links->next_entity) != 0) {
                    std::uint64_t to = 0;
                    if (step(links->next_entity, true, &to) && in_registry(to)) {
                        rl.has_next = true;
                        rl.new_next = to;
                    } else {
                        rl.has_next = true;
                        rl.new_next = 0;
                    }
                }
                if (rl.has_prev || rl.has_next) chain_relink->relinks.push_back(rl);
            }
            if (new_first != head->first_entity || new_last != head->last_entity) {
                std::string head_why;
                auto patched = core::objects::PatchBlockChainHead(
                    objects, header_frame, version, new_first, new_last, &head_why);
                if (!patched.has_value()) {
                    return "行数刀块面联动失败（AC1015 块头链头改写）：" + head_why;
                }
                const std::uint64_t old_end =
                    static_cast<std::uint64_t>(header_frame.BodyEnd()) + 2;
                value_shifts->push_back(
                    {old_end, static_cast<std::int64_t>(patched->size()) -
                                  static_cast<std::int64_t>(old_end -
                                                            header_frame.MsStart())});
                (*value_frames)[block] = std::move(*patched);
                chain_relink->head_change = true;
                chain_relink->new_first = new_first;
                chain_relink->new_last = new_last;
            }
        } else {
            std::string why;
            auto patched = core::objects::PatchBlockHeaderRemoveOwned(
                objects, header_frame, version, drops, &why);
            if (!patched.has_value()) {
                return "行数刀块面联动失败（块头 owned 摘除）：" + why;
            }
            const std::uint64_t old_end =
                static_cast<std::uint64_t>(header_frame.BodyEnd()) + 2;
            value_shifts->push_back(
                {old_end, static_cast<std::int64_t>(patched->size()) -
                              static_cast<std::int64_t>(old_end - header_frame.MsStart())});
            (*value_frames)[block] = std::move(*patched);
        }

        for (const auto& mv : moves) {
            const double new_y_start = -mv.new_key_start;
            const double new_y_end = -mv.new_key_end;
            core::objects::GeometryMutator mutator =
                [new_y_start, new_y_end](std::int16_t type_code,
                                         const core::objects::GeometryEditView& view,
                                         std::string* reject_reason)
                -> core::objects::GeometryEditStatus {
                using core::objects::GeometryEditStatus;
                if (type_code != kTypeLine || view.line == nullptr) {
                    if (reject_reason != nullptr) {
                        *reject_reason = "行数刀块面联动改值器：命中帧不是 LINE 族";
                    }
                    return GeometryEditStatus::kRejected;
                }
                view.line->end.y = new_y_end;
                view.line->start.y = new_y_start;
                return GeometryEditStatus::kApplied;
            };
            edit_map->emplace(mv.handle, std::move(mutator));
        }
    }
    return "";
}

namespace {

double MapKeyInsert(double k, double cut, double shift) {
    return k > cut + kEps ? k + shift : k;
}

struct GeneralScan {
    std::vector<std::uint64_t> drops;
    struct Move {
        std::uint64_t handle = 0;
        core::EntityType type = core::EntityType::kLine;
        double new_key_start = 0.0;
        double new_key_end = 0.0;
    };
    std::vector<Move> moves;
    const core::Line* sample = nullptr;
    const core::Entity* sample_entity = nullptr;
    double q_min = 0.0;
    double q_max = 0.0;
    std::vector<double> secondary;
};

bool ScanMembers(const core::Document& doc, std::uint64_t block, const SyncPlan& plan,
                 GeneralScan* scan) {
    bool q_init = false;
    for (const auto& e : doc.Entities()) {
        if (e == nullptr || e->OwnerHandle() != block || !MovableKind(e->Type())) continue;
        if (const auto* l = dynamic_cast<const core::Line*>(e.get())) {
            const auto& s = l->Start();
            const auto& t = l->End();
            const bool degenerate =
                std::fabs(s.x - t.x) <= kEps && std::fabs(s.y - t.y) <= kEps;
            if (degenerate) continue;
            const bool perp = std::fabs(s.y - t.y) <= kEps;
            if (perp) {

                if (scan->sample == nullptr) {
                    scan->sample = l;
                    scan->sample_entity = e.get();
                }
                if (!q_init) {
                    scan->q_min = std::min(s.x, t.x);
                    scan->q_max = std::max(s.x, t.x);
                    q_init = true;
                } else {
                    scan->q_min = std::min({scan->q_min, s.x, t.x});
                    scan->q_max = std::max({scan->q_max, s.x, t.x});
                }
                if (!plan.insert) {
                    const double k0 = RowKey(s.y);
                    if (k0 > plan.win_lo + kEps && k0 <= plan.win_hi + kEps) {
                        scan->drops.push_back(l->HandleId());
                        continue;
                    }
                }
            } else {
                scan->secondary.push_back(s.x);
            }
            const double k0 = RowKey(s.y);
            const double k1 = RowKey(t.y);
            const double m0 = plan.insert ? MapKeyInsert(k0, plan.cut, plan.shift)
                                          : MapKey(k0, plan.win_lo, plan.win_hi);
            const double m1 = plan.insert ? MapKeyInsert(k1, plan.cut, plan.shift)
                                          : MapKey(k1, plan.win_lo, plan.win_hi);
            if (std::fabs(m0 - m1) <= kEps && std::fabs(s.x - t.x) <= kEps) {
                scan->drops.push_back(l->HandleId());
                continue;
            }
            if (std::fabs(m0 - k0) > kEps || std::fabs(m1 - k1) > kEps) {
                scan->moves.push_back({l->HandleId(), l->Type(), m0, m1});
            }
            continue;
        }
        double y = 0.0;
        if (!TextKeyY(*e, &y)) continue;
        const double k0 = RowKey(y);
        if (!plan.insert && k0 > plan.win_lo + kEps && k0 < plan.win_hi - kEps) {
            scan->drops.push_back(e->HandleId());
            continue;
        }
        const double m0 = plan.insert ? MapKeyInsert(k0, plan.cut, plan.shift)
                                      : MapKey(k0, plan.win_lo, plan.win_hi);
        if (std::fabs(m0 - k0) > kEps) {
            scan->moves.push_back({e->HandleId(), e->Type(), m0, m0});
        }
    }
    return true;
}

}

std::string PlanTableRowBlockSyncs(
    const core::Document& doc, core::DwgVersion version,
    const std::vector<TableRowBlockSyncEntry>& entries,
    const std::map<std::uint64_t, std::size_t>& frame_by_handle,
    const std::vector<core::objects::ObjectFrame>& frames,
    const std::vector<std::uint8_t>& objects,
    const std::set<std::uint64_t>& pending_delete,
    core::objects::GeometryEditMap* edit_map,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* value_frames,
    std::vector<ValueShift>* value_shifts,
    std::set<std::uint64_t>* planned_drops,
    std::vector<core::objects::EditOpsReport::Added>* added,
    std::uint64_t* max_handle, std::set<std::uint64_t>* used_new_handles) {
    for (const auto& entry : entries) {
        const core::Table* table = FindTable(doc, entry.table_handle);
        if (table == nullptr) {
            return "行刀块面联动失败：" + Hex64s(entry.table_handle) +
                   " 530 表实体回读不到（预判面账不合）";
        }
        const std::uint64_t block = table->BlockHeaderHandle();
        if (block == 0) continue;
        if (version == core::DwgVersion::kAc1015) {
            return "行刀块面联动失败：AC1015 源 remove/insert 腿未接链形（shrink 腿 "
                   "t0465 已收；本两腿登记遗留）⇒ 宁不改";
        }
        const auto hit = frame_by_handle.find(block);
        if (hit == frame_by_handle.end() || hit->second >= frames.size()) continue;

        std::vector<double> bounds;
        for (const auto& e : doc.Entities()) {
            if (e == nullptr || e->OwnerHandle() != block) continue;
            const auto* l = dynamic_cast<const core::Line*>(e.get());
            if (l == nullptr) continue;
            const auto& s = l->Start();
            const auto& t = l->End();
            if (std::fabs(s.y - t.y) > kEps || std::fabs(s.x - t.x) <= kEps) continue;
            bounds.push_back(RowKey(s.y));
        }
        std::sort(bounds.begin(), bounds.end());
        bounds.erase(std::unique(bounds.begin(), bounds.end(),
                                 [](double a, double b) { return std::fabs(a - b) <= kEps; }),
                     bounds.end());
        if (static_cast<int>(bounds.size()) != entry.orig_rows + 1) {
            return "行刀块面联动失败：" + Hex64s(entry.table_handle) + " 显示块边界枚数 " +
                   std::to_string(bounds.size()) + " ≠ 模型行数+1（" +
                   std::to_string(entry.orig_rows + 1) + "）——非标准网格或装饰未抹平"
                   "（C# 同款停闸），宁不改";
        }
        if (entry.at < 0 || entry.count < 1 ||
            (entry.insert && entry.at > static_cast<int>(bounds.size()) - 1) ||
            (!entry.insert &&
             entry.at + entry.count > static_cast<int>(bounds.size()) - 1)) {
            return "行刀块面联动失败：" + Hex64s(entry.table_handle) +
                   " 窗口越出边界集（at=" + std::to_string(entry.at) + " count=" +
                   std::to_string(entry.count) + "），宁不改";
        }
        const SyncPlan plan = [&]() {
            SyncPlan p;
            p.insert = entry.insert;
            if (entry.insert) {
                p.cut = bounds[static_cast<std::size_t>(entry.at)];
                const std::size_t last = bounds.size() - 1;
                p.band = static_cast<std::size_t>(entry.at) < last
                             ? bounds[static_cast<std::size_t>(entry.at) + 1] - p.cut
                             : bounds[last] - bounds[last - 1];
                p.shift = p.band * static_cast<double>(entry.count);
            } else {
                p.win_lo = bounds[static_cast<std::size_t>(entry.at)];
                p.win_hi = bounds[static_cast<std::size_t>(entry.at + entry.count)];
            }
            return p;
        }();
        if ((plan.insert && plan.band <= kEps) ||
            (!plan.insert && plan.win_hi - plan.win_lo <= kEps)) {
            return "行刀块面联动失败：" + Hex64s(entry.table_handle) +
                   " 窗高/带宽非正（行高全零？），宁不改";
        }

        GeneralScan scan;
        ScanMembers(doc, block, plan, &scan);
        for (const std::uint64_t h : scan.drops) {
            if (pending_delete.count(h) != 0 || planned_drops->count(h) != 0) {
                return "行刀块面联动失败：显示块成员 " + Hex64s(h) +
                       " 已在本单删除账 ⇒ 逐帧互斥，须分单";
            }
        }
        for (const auto& mv : scan.moves) {
            if (edit_map->count(mv.handle) != 0 || value_frames->count(mv.handle) != 0 ||
                pending_delete.count(mv.handle) != 0) {
                return "行刀块面联动失败：显示块成员 " + Hex64s(mv.handle) +
                       " 与本单值级刀/删除刀同柄 ⇒ 逐帧互斥，须分单";
            }
        }

        if (!scan.drops.empty()) {
            for (const std::uint64_t h : scan.drops) planned_drops->insert(h);
            const auto& header_frame = frames[hit->second];
            std::string why;
            auto patched = core::objects::PatchBlockHeaderRemoveOwned(
                objects, header_frame, version, scan.drops, &why);
            if (!patched.has_value()) {
                return "行刀块面联动失败（块头 owned 摘除）：" + why;
            }
            const std::uint64_t old_end =
                static_cast<std::uint64_t>(header_frame.BodyEnd()) + 2;
            value_shifts->push_back(
                {old_end, static_cast<std::int64_t>(patched->size()) -
                              static_cast<std::int64_t>(old_end - header_frame.MsStart())});
            (*value_frames)[block] = std::move(*patched);
        }

        for (const auto& mv : scan.moves) {
            const double new_y_start = -mv.new_key_start;
            const double new_y_end = -mv.new_key_end;
            if (mv.type == core::EntityType::kLine) {
                core::objects::GeometryMutator mutator =
                    [new_y_start, new_y_end](
                        std::int16_t type_code,
                        const core::objects::GeometryEditView& view,
                        std::string* reject_reason) -> core::objects::GeometryEditStatus {
                    using core::objects::GeometryEditStatus;
                    if (type_code != kTypeLine || view.line == nullptr) {
                        if (reject_reason != nullptr)
                            *reject_reason = "行刀块面联动改值器：命中帧不是 LINE 族";
                        return GeometryEditStatus::kRejected;
                    }
                    view.line->start.y = new_y_start;
                    view.line->end.y = new_y_end;
                    return GeometryEditStatus::kApplied;
                };
                edit_map->emplace(mv.handle, std::move(mutator));
                continue;
            }
            const bool is_mtext = mv.type == core::EntityType::kMText;
            core::objects::GeometryMutator mutator =
                [is_mtext, new_y_start](std::int16_t type_code,
                                        const core::objects::GeometryEditView& view,
                                        std::string* reject_reason)
                    -> core::objects::GeometryEditStatus {
                using core::objects::GeometryEditStatus;
                if (is_mtext) {
                    if (type_code != kTypeMText || view.mtext == nullptr) {
                        if (reject_reason != nullptr)
                            *reject_reason = "行刀块面联动改值器：命中帧不是 MTEXT 族";
                        return GeometryEditStatus::kRejected;
                    }
                    view.mtext->insertion.y = new_y_start;
                    return GeometryEditStatus::kApplied;
                }
                if (type_code != kTypeText || view.text == nullptr) {
                    if (reject_reason != nullptr)
                        *reject_reason = "行刀块面联动改值器：命中帧不是 TEXT 族";
                    return GeometryEditStatus::kRejected;
                }
                view.text->insertion_y = new_y_start;
                if (std::fabs(view.text->alignment_y - view.text->insertion_y) > kEps ||
                    std::fabs(view.text->alignment_x - view.text->insertion_x) > kEps) {
                    view.text->alignment_y = new_y_start;
                }
                return GeometryEditStatus::kApplied;
            };
            edit_map->emplace(mv.handle, std::move(mutator));
        }

        if (plan.insert) {
            if (scan.sample == nullptr || scan.secondary.empty() || scan.q_min > scan.q_max) {
                return "行刀块面联动失败：" + Hex64s(entry.table_handle) +
                       " 补带网格取不到样本/次轴边界（C# CanEmitNewGrid 同款停闸），宁不改";
            }

            if (scan.sample_entity->Properties().Invisible()) {
                return "行刀块面联动失败：" + Hex64s(entry.table_handle) +
                       " 网格样本不可见（h=" + Hex64s(scan.sample_entity->HandleId()) +
                       "）⇒ 新线属性会走样，宁不改";
            }
            std::vector<double> secondary = scan.secondary;
            std::sort(secondary.begin(), secondary.end());
            secondary.erase(std::unique(secondary.begin(), secondary.end(),
                                        [](double a, double b) {
                                            return std::fabs(a - b) <= kEps;
                                        }),
                            secondary.end());
            std::vector<std::uint64_t> new_handles;
            std::uint64_t next_handle = *max_handle + 1;
            const auto emit_line = [&](double x1, double y1, double x2, double y2,
                                       std::string* err) -> bool {
                core::objects::EditOp lop;
                lop.kind = core::objects::EditOp::Kind::kAddLine;
                lop.x1 = x1;
                lop.y1 = y1;
                lop.x2 = x2;
                lop.y2 = y2;
                core::objects::FrameContext ctx;
                ctx.entmode = 0;
                ctx.owner_handle = block;
                ctx.color = static_cast<std::uint16_t>(
                    scan.sample_entity->Properties().ColorIndex());
                ctx.layer_handle = scan.sample_entity->LayerHandle();
                std::string why;
                auto frame = core::objects::BuildEntityFrame(version, next_handle, kTypeLine,
                                                             lop, ctx, &why);
                if (!frame.has_value()) {
                    *err = "行刀块面联动失败（新网格线帧发射）：" + why;
                    return false;
                }
                added->push_back({next_handle, kTypeLine, std::move(*frame)});
                used_new_handles->insert(next_handle);
                new_handles.push_back(next_handle);
                *max_handle = next_handle;
                ++next_handle;
                return true;
            };
            std::string emit_err;
            for (int k = 1; k <= entry.count && emit_err.empty(); ++k) {
                const double y = -(plan.cut + plan.band * static_cast<double>(k));
                emit_line(scan.q_min, y, scan.q_max, y, &emit_err);
            }
            for (const double x : secondary) {
                if (!emit_err.empty()) break;
                emit_line(x, -plan.cut, x, -(plan.cut + plan.shift), &emit_err);
            }
            if (!emit_err.empty()) return emit_err;
            if (!new_handles.empty()) {
                const auto& header_frame = frames[hit->second];
                std::string why;
                auto patched = core::objects::PatchBlockHeaderAttachOwnedMulti(
                    objects, header_frame, version, new_handles, &why);
                if (!patched.has_value()) {
                    return "行刀块面联动失败（块头 owned 挂接）：" + why;
                }
                const std::uint64_t old_end =
                    static_cast<std::uint64_t>(header_frame.BodyEnd()) + 2;
                value_shifts->push_back(
                    {old_end, static_cast<std::int64_t>(patched->size()) -
                                  static_cast<std::int64_t>(old_end - header_frame.MsStart())});
                (*value_frames)[block] = std::move(*patched);
            }
        }
    }
    return "";
}

}
