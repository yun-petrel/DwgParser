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
#include <cstdlib>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/document.hpp"
#include "dwg/core/format/container_r2004.hpp"
#include "dwg/core/format/container_r2007.hpp"
#include "dwg/core/model/entities/table.hpp"
#include "dwg/core/model/entities/table_content.hpp"
#include "dwg/core/objects/handle_map.hpp"
#include "dwg/core/objects/object_rescan.hpp"
#include "dwg/core/objects/object_walker.hpp"
#include "dwg/core/version.hpp"
#include "write_export_internal.hpp"

namespace dwg::api::edit_ops_detail {

inline constexpr int kRelativeCodes[] = {6, 8, 10, 12, 14};

inline bool IsRelativeCode(int code) noexcept {
    for (const int c : kRelativeCodes)
        if (c == code) return true;
    return false;
}

inline std::string Hex(uint64_t v) { return Hex64(v); }

struct TableTriple {
    std::uint64_t table = 0;
    std::uint64_t content = 0;
    std::uint64_t geometry = 0;
};

inline const core::Table* FindTable(const core::Document& doc, std::uint64_t handle) {
    for (const auto& e : doc.Entities()) {
        if (e != nullptr && e->HandleId() == handle)
            return dynamic_cast<const core::Table*>(e.get());
    }
    return nullptr;
}

inline bool CompanionGrid(const core::Document& doc, std::uint64_t handle, int* rows,
                          int* cols) {
    for (const auto& e : doc.CompanionObjects()) {
        if (e == nullptr || e->HandleId() != handle) continue;
        if (const auto* c = dynamic_cast<const core::TableContent*>(e.get())) {
            *rows = static_cast<int>(c->Rows().size());
            *cols = static_cast<int>(c->Columns().size());
            return true;
        }
        if (const auto* g = dynamic_cast<const core::TableGeometry*>(e.get())) {
            *rows = g->NumRows();
            *cols = g->NumCols();
            return true;
        }
    }
    return false;
}

struct PairDecision {
    bool resolved = false;
    std::uint64_t handle = 0;
    std::string reason;
};

inline PairDecision DecidePair(bool binder_bound, std::uint64_t binder_handle,
                               const std::string& binder_why, bool legacy_unique,
                               std::uint64_t legacy_handle, int legacy_count,
                               bool allow_expansion, const std::string& legacy_why) {
    if (binder_bound) {
        if (legacy_unique && legacy_handle != binder_handle) {
            return {false, 0, "射程外：旧按行列数配到 " + Hex(legacy_handle) + "、硬链绑定面配到 " +
                                  Hex(binder_handle) + " ⇒ 两把尺打架，不猜。"};
        }
        if (legacy_unique || allow_expansion) return {true, binder_handle, {}};
        return {false, 0,
                legacy_why + "；硬链绑定面（xdic→ACAD_XREC_ROUNDTRIP→record-owner）可唯一解出 " +
                    Hex(binder_handle) +
                    " ⇒ [表伴生配对] 此处绑定面可唯一解出但能力未开放"
                    "（置 DWGPARSER_TABLE_BIND_EXPAND=1 可单独开放；默认保持旧拒）。"};
    }
    if (legacy_unique) return {true, legacy_handle, {}};
    if (!binder_why.empty()) {
        return {false, 0,
                "射程外：硬链绑定面判「" + binder_why +
                    "」⇒ 该表没有经 530.xdic→XRECORD 链认领的伴侣；旧按行列数解出 " +
                    std::to_string(legacy_count) + " 枚候选不算（不按形近猜）。"};
    }
    return {false, 0, legacy_why};
}

inline std::string ResolveTriple(const core::Document& doc, std::uint64_t handle,
                                 const std::string& side,
                                 const std::optional<std::pair<int, int>>& pin,
                                 TableTriple* triple, const core::Table** table_out) {
    triple->table = triple->content = triple->geometry = 0;
    if (table_out != nullptr) *table_out = nullptr;
    const core::Table* table = FindTable(doc, handle);
    if (table == nullptr)
        return "射程外：" + side + " h=" + Hex(handle) + " 在对象流里没有对应记录。";
    const int rows = table->Rows();
    const int cols = table->Columns();
    if (pin.has_value() && (rows != pin->first || cols != pin->second))
        return "射程外：" + side + " h=" + Hex(handle) + " 实际 " + std::to_string(rows) + "×" +
               std::to_string(cols) + " ≠ 期望 " + std::to_string(pin->first) + "×" +
               std::to_string(pin->second) + "（调用方按期望行列摊逐格值，对不上就会摊错格）。";

    bool allow_expansion = false;
    if (const char* v = std::getenv("DWGPARSER_TABLE_BIND_EXPAND"))
        allow_expansion = std::string_view(v) == "1" || std::string_view(v) == "true";

    const auto pair_face = [&](bool want_content, std::uint64_t* out) -> std::string {

        int cand_count = 0;
        std::uint64_t cand = 0;
        for (const auto& e : doc.CompanionObjects()) {
            if (e == nullptr || e->HandleId() == handle) continue;
            const bool is_face = want_content
                                     ? e->Type() == core::EntityType::kTableContent
                                     : e->Type() == core::EntityType::kTableGeometry;
            if (!is_face) continue;
            int r = 0;
            int c = 0;
            if (!CompanionGrid(doc, e->HandleId(), &r, &c)) continue;
            if (r != rows || c != cols) continue;
            ++cand_count;
            if (cand_count == 1) cand = e->HandleId();
        }

        const auto& link = table->Companion();
        const bool bound = link.bound;
        const std::uint64_t binder =
            bound ? (want_content ? link.content_handle : link.geometry_handle) : 0;
        const std::string face_label =
            want_content ? "TABLECONTENT(531)" : "TABLEGEOMETRY(532)";
        const std::string legacy_why =
            "射程外：" + side + " h=" + Hex(handle) + "（" + std::to_string(rows) + "×" +
            std::to_string(cols) + "）" +
            (cand_count == 0 ? "未找到" : "找到 " + std::to_string(cand_count) + " 枚") +
            "可唯一配对的 " + face_label + " ⇒ 半面移植 = 两面不一致，宁可不改。";
        const PairDecision d = DecidePair(bound && binder != 0, binder,
                                          bound ? std::string{} : link.fail_reason,
                                          cand_count == 1, cand, cand_count, allow_expansion,
                                          legacy_why);
        if (!d.resolved) return d.reason;
        *out = d.handle;
        return {};
    };

    TableTriple t;
    t.table = handle;
    if (std::string why = pair_face(true, &t.content); !why.empty()) return why;
    if (std::string why = pair_face(false, &t.geometry); !why.empty()) return why;
    *triple = t;
    if (table_out != nullptr) *table_out = table;
    return {};
}

}

namespace dwg::api::edit_ops_detail {

inline const core::TableContent* FindTableContent(const core::Document& doc,
                                                  std::uint64_t handle) {
    for (const auto& e : doc.CompanionObjects()) {
        const auto* t = dynamic_cast<const core::TableContent*>(e.get());
        if (t != nullptr && t->HandleId() == handle) return t;
    }
    return nullptr;
}

inline bool ParseTableSections(const std::vector<std::uint8_t>& file, core::DwgVersion version,
                               std::vector<std::uint8_t>* objects,
                               std::vector<std::uint8_t>* handles, std::string* why) {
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

inline bool WalkTableFrames(const std::vector<std::uint8_t>& objects,
                            const std::vector<std::uint8_t>& handles,
                            core::DwgVersion version,
                            std::vector<core::objects::ObjectFrame>* frames,
                            std::string* why) {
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

inline bool SliceTableFrame(const std::vector<std::uint8_t>& objects,
                            const std::map<std::uint64_t, core::objects::ObjectFrame>& by_handle,
                            std::uint64_t handle, std::vector<std::uint8_t>* out) {
    const auto it = by_handle.find(handle);
    if (it == by_handle.end()) return false;
    const auto& f = it->second;
    const std::uint64_t end = static_cast<std::uint64_t>(f.BodyEnd()) + 2;
    if (f.MsStart() >= objects.size() || end > objects.size()) return false;
    out->assign(objects.begin() + static_cast<std::ptrdiff_t>(f.MsStart()),
                objects.begin() + static_cast<std::ptrdiff_t>(end));
    return true;
}

inline std::map<std::uint64_t, core::objects::ObjectFrame> IndexTableFrames(
    const std::vector<core::objects::ObjectFrame>& frames) {
    std::map<std::uint64_t, core::objects::ObjectFrame> by_handle;
    for (const auto& f : frames) by_handle.emplace(f.Handle(), f);
    return by_handle;
}

}
