#include "edit_ops_apply_internal.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <tuple>
#include <utility>

#include "dwg/core/document.hpp"
#include "dwg/core/model/entities/mtext.hpp"
#include "dwg/core/model/entities/table.hpp"
#include "dwg/core/model/entities/text.hpp"
#include "write_export_internal.hpp"

namespace dwg::api {

namespace {

struct CellBand {
    double x0 = 0.0, x1 = 0.0, y0 = 0.0, y1 = 0.0;
};

bool TableCellBandOf(const dwg::core::Table& table, int row, int col, CellBand* band) {
    const int rows = table.Rows();
    const int cols = table.Columns();
    if (rows <= 0 || cols <= 0 || row < 0 || col < 0 || row >= rows || col >= cols) {
        return false;
    }
    const auto& col_w = table.ColWidths();
    const auto& row_h = table.RowHeights();
    if (col_w.size() != static_cast<std::size_t>(cols) ||
        row_h.size() != static_cast<std::size_t>(rows)) {
        return false;
    }
    for (const double v : col_w) {
        if (!(v > 0.0)) return false;
    }
    for (const double v : row_h) {
        if (!(v > 0.0)) return false;
    }
    const auto& cells = table.Cells();
    const std::size_t idx = static_cast<std::size_t>(row) * static_cast<std::size_t>(cols) +
                            static_cast<std::size_t>(col);
    if (idx >= cells.size()) return false;
    const int mw = std::clamp(cells[idx].merged_width, 1, cols - col);
    const int mh = std::clamp(cells[idx].merged_height, 1, rows - row);
    std::vector<double> col_edge(static_cast<std::size_t>(cols) + 1, 0.0);
    std::vector<double> row_edge(static_cast<std::size_t>(rows) + 1, 0.0);
    for (int c = 0; c < cols; ++c) {
        col_edge[static_cast<std::size_t>(c) + 1] =
            col_edge[static_cast<std::size_t>(c)] + col_w[static_cast<std::size_t>(c)];
    }
    for (int r = 0; r < rows; ++r) {
        row_edge[static_cast<std::size_t>(r) + 1] =
            row_edge[static_cast<std::size_t>(r)] + row_h[static_cast<std::size_t>(r)];
    }
    band->x0 = col_edge[static_cast<std::size_t>(col)];
    band->x1 = col_edge[static_cast<std::size_t>(col + mw)];
    band->y0 = -row_edge[static_cast<std::size_t>(row + mh)];
    band->y1 = -row_edge[static_cast<std::size_t>(row)];
    return true;
}

}

std::vector<std::uint64_t> ResolveTableCellMirrors(const core::Document& doc,
                                                   std::uint64_t table_handle, int row,
                                                   int col) {
    std::vector<std::uint64_t> mirrors;
    const dwg::core::Table* table = nullptr;
    for (const auto& e : doc.Entities()) {
        if (e && e->HandleId() == table_handle) {
            table = dynamic_cast<const dwg::core::Table*>(e.get());
            break;
        }
    }
    if (table == nullptr) return mirrors;
    const std::uint64_t block = table->BlockHeaderHandle();
    if (block == 0) return mirrors;
    CellBand band;
    if (!TableCellBandOf(*table, row, col, &band)) return mirrors;
    for (const auto& e : doc.Entities()) {
        if (!e || e->OwnerHandle() != block) continue;
        if (e->Type() != core::EntityType::kText && e->Type() != core::EntityType::kMText) {
            continue;
        }
        double x = 0.0, y = 0.0;
        if (e->Type() == core::EntityType::kText) {
            const auto p = static_cast<const core::Text&>(*e).Insertion();
            x = p.x;
            y = p.y;
        } else {
            const auto p = static_cast<const core::MText&>(*e).Insertion();
            x = p.x;
            y = p.y;
        }
        if (x >= band.x0 && x <= band.x1 && y >= band.y0 && y <= band.y1) {
            mirrors.push_back(e->HandleId());
        }
    }
    return mirrors;
}

std::string SyncTableCellMirrors(
    const core::Document& doc, core::DwgVersion version, const std::vector<EditOp>& ops,
    const std::vector<OpOutcome>& outcomes, const std::vector<std::uint8_t>& objects,
    const std::map<std::uint64_t, std::size_t>& frame_by_handle,
    const std::vector<core::objects::ObjectFrame>& frames,
    core::objects::GeometryEditMap* edit_map, std::uint64_t* max_handle,
    std::set<std::uint64_t>* used_new_handles,
    std::vector<core::objects::EditOpsReport::Added>* added,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* value_frames,
    std::vector<ValueShift>* value_shifts) {

    std::set<std::tuple<std::uint64_t, int, int>> done;
    std::map<std::uint64_t, std::string> mirror_texts;
    std::map<std::uint64_t, std::vector<std::pair<std::size_t, CellBand>>> creat;
    for (std::size_t i = 0; i < ops.size(); ++i) {
        if (ops[i].kind != EditOp::Kind::kSetTableCell) continue;
        if (outcomes[i].status == OpOutcome::Status::kRejected) continue;
        if (ops[i].text.empty()) continue;
        const auto key = std::make_tuple(ops[i].target, ops[i].table_row, ops[i].table_col);
        if (!done.insert(key).second) continue;
        const dwg::core::Table* table = nullptr;
        for (const auto& e : doc.Entities()) {
            if (e && e->HandleId() == ops[i].target) {
                table = dynamic_cast<const dwg::core::Table*>(e.get());
                break;
            }
        }
        if (table == nullptr || table->BlockHeaderHandle() == 0) continue;
        const std::uint64_t block = table->BlockHeaderHandle();
        CellBand band;
        if (!TableCellBandOf(*table, ops[i].table_row, ops[i].table_col, &band)) continue;
        std::vector<std::uint64_t> in_band;
        for (const auto& e : doc.Entities()) {
            if (!e || e->OwnerHandle() != block) continue;
            if (e->Type() != core::EntityType::kText &&
                e->Type() != core::EntityType::kMText) {
                continue;
            }
            double x = 0.0, y = 0.0;
            if (e->Type() == core::EntityType::kText) {
                const auto p = static_cast<const core::Text&>(*e).Insertion();
                x = p.x;
                y = p.y;
            } else {
                const auto p = static_cast<const core::MText&>(*e).Insertion();
                x = p.x;
                y = p.y;
            }
            if (x >= band.x0 && x <= band.x1 && y >= band.y0 && y <= band.y1) {
                in_band.push_back(e->HandleId());
            }
        }
        if (!in_band.empty()) {
            for (const auto mh : in_band) mirror_texts[mh] = ops[i].text;
            continue;
        }

        creat[block].push_back({i, band});
    }

    if (!mirror_texts.empty()) {
        std::vector<EntityGeometryEdit> mirror_edits;
        mirror_edits.reserve(mirror_texts.size());
        for (const auto& [mh, text] : mirror_texts) {
            if (edit_map->count(mh) != 0) continue;
            EntityGeometryEdit me;
            me.handle = mh;
            me.strings["text"] = text;
            mirror_edits.push_back(std::move(me));
        }
        if (!mirror_edits.empty()) {
            std::string why;
            auto mirror_map = BuildGeometryEditMap(mirror_edits, version, &why);
            if (!mirror_map.has_value()) return "显示块镜像同步登记失败：" + why;
            for (auto& [mh, mut] : *mirror_map) {
                edit_map->emplace(mh, std::move(mut));
            }
        }
    }

    for (const auto& [block, items] : creat) {

        double height = 2.5;
        for (const auto& e : doc.Entities()) {
            if (e && e->OwnerHandle() == block) {
                if (e->Type() == core::EntityType::kText) {
                    height = static_cast<const core::Text&>(*e).Height();
                    break;
                }
                if (e->Type() == core::EntityType::kMText) {
                    height = static_cast<const core::MText&>(*e).Height();
                    break;
                }
            }
        }
        const auto fit = frame_by_handle.find(block);
        if (fit == frame_by_handle.end()) {

            continue;
        }
        const auto& header_frame = frames[fit->second];
        const dwg::core::Table* table = nullptr;
        for (const auto& e : doc.Entities()) {
            if (e && e->HandleId() == ops[items.front().first].target) {
                table = dynamic_cast<const dwg::core::Table*>(e.get());
                break;
            }
        }
        std::vector<std::uint64_t> new_handles;
        for (const auto& [i, band] : items) {
            core::objects::EditOp mop;
            mop.kind = core::objects::EditOp::Kind::kAddMText;
            mop.text = ops[i].text;
            mop.x1 = (band.x0 + band.x1) / 2.0;

            mop.y1 = (band.y0 + band.y1) / 2.0;
            mop.height = height;
            mop.attachment = 5;
            core::objects::FrameContext mctx;
            mctx.entmode = 0;
            mctx.owner_handle = block;
            mctx.color = 256;
            if (table != nullptr) mctx.layer_handle = table->LayerHandle();
            const std::uint64_t h = *max_handle + 1;
            std::string why;
            auto frame =
                core::objects::BuildEntityFrame(version, h, kTypeMText, mop, mctx, &why);
            if (!frame) return "显示块镜像补造失败（MTEXT 帧发射）：" + why;
            added->push_back({h, kTypeMText, std::move(*frame)});
            used_new_handles->insert(h);
            *max_handle = h;
            new_handles.push_back(h);
        }
        std::string why;
        auto patched = core::objects::PatchBlockHeaderAttachOwnedMulti(
            objects, header_frame, version, new_handles, &why);
        if (!patched.has_value()) {
            return "显示块镜像补造失败（块头 owned 挂接）：" + why;
        }
        const std::uint64_t old_end = static_cast<std::uint64_t>(header_frame.BodyEnd()) + 2;
        value_shifts->push_back(
            {old_end, static_cast<std::int64_t>(patched->size()) -
                          static_cast<std::int64_t>(old_end - header_frame.MsStart())});
        (*value_frames)[block] = std::move(*patched);
    }
    return "";
}

}
