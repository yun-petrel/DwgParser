#include "edit_ops_apply_internal.hpp"

#include <cctype>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/document.hpp"
#include "dwg/core/model/entity.hpp"
#include "write_export_internal.hpp"

namespace dwg::api {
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

bool IsAttrKind(EditOp::Kind kind) {
    using K = EditOp::Kind;
    return kind == K::kSetColor || kind == K::kSetLinetype || kind == K::kSetLineWeight ||
           kind == K::kSetDimStyle || kind == K::kSetTextStyle || kind == K::kSetTableStyle;
}

}

void PlanEntityAttrOps(
    const EntityAttrPlanContext& ctx, EditOpsResult* result,
    std::map<std::uint64_t, std::vector<EntityAttrPlanOp>>* plan,
    std::map<std::uint64_t, std::vector<std::size_t>>* plan_indices) {
    const auto& ops = *ctx.ops;
    const auto& frame_by_handle = *ctx.frame_by_handle;
    const auto& pending_delete = *ctx.pending_delete;
    const auto& layer_entity_handles = *ctx.layer_entity_handles;
    std::map<std::uint64_t, const core::Entity*> entity_by_handle;
    if (ctx.doc != nullptr) {
        for (const auto& e : ctx.doc->Entities()) {
            if (e != nullptr) entity_by_handle.emplace(e->HandleId(), e.get());
        }
    }
    const std::map<std::string, std::uint64_t> kEmptyTable;
    for (std::size_t i = 0; i < ops.size(); ++i) {
        const auto& op = ops[i];
        if (!IsAttrKind(op.kind)) continue;
        auto& o = result->outcomes[i];
        const auto reject = [&](std::string reason) {
            o.status = OpOutcome::Status::kRejected;
            o.applied = false;
            o.reason = std::move(reason);
        };
        const char* opname = op.kind == EditOp::Kind::kSetColor       ? "setColor"
                             : op.kind == EditOp::Kind::kSetLinetype  ? "setLinetype"
                             : op.kind == EditOp::Kind::kSetLineWeight ? "setLineWeight"
                             : op.kind == EditOp::Kind::kSetDimStyle  ? "setDimStyle"
                             : op.kind == EditOp::Kind::kSetTextStyle ? "setTextStyle"
                                                                      : "setTableStyle";
        const std::uint64_t h = op.target;
        if (frame_by_handle.find(h) == frame_by_handle.end()) {
            reject("句柄 0x" + Hex64(h) + " 不在本图对象流");
            continue;
        }
        if (pending_delete.count(h) != 0) {
            reject(std::string("delete 与同柄") + opname + "逐帧互斥（须分单）");
            continue;
        }
        if (layer_entity_handles.count(h) != 0) {
            reject(std::string("setLayer 与同柄") + opname + "逐帧互斥（须分单）");
            continue;
        }
        const auto eit = entity_by_handle.find(h);
        if (eit == entity_by_handle.end() || eit->second == nullptr) {
            reject(std::string(opname) + " 只作用于本图可绘制实体（句柄不是实体或类型不支持）");
            continue;
        }
        const core::Entity& e = *eit->second;
        if (e.Properties().EntMode() == 0) {
            reject(std::string(opname) + " 只作用于顶层实体（entMode!=0）；块内实体不支持");
            continue;
        }
        EntityAttrPlanOp rec;
        if (op.kind == EditOp::Kind::kSetColor) {
            rec.field = EntityAttrPlanOp::Field::kColor;
            rec.color = op.attr_color;
            if (rec.color < 0 || rec.color > 256) {
                reject("setColor 的 color 须为 0..256 的整数");
                continue;
            }
        } else if (op.kind == EditOp::Kind::kSetLineWeight) {
            rec.field = EntityAttrPlanOp::Field::kLineWeight;
            rec.line_weight_raw = op.line_weight_raw;
            const int lw = rec.line_weight_raw;
            if (!((lw >= 0 && lw <= 23) || lw == 29 || lw == 30 || lw == 31)) {
                reject("setLineWeight 的 lineweight 须为 0..23/29/30/31");
                continue;
            }
        } else if (op.kind == EditOp::Kind::kSetLinetype) {
            rec.field = EntityAttrPlanOp::Field::kLinetype;
            if (AsciiIEqual(op.linetype_name, "ByLayer")) {
                rec.ltype_flags = 0;
                rec.target_handle = 0;
            } else if (AsciiIEqual(op.linetype_name, "ByBlock")) {
                rec.ltype_flags = 1;
                rec.target_handle = 0;
            } else if (AsciiIEqual(op.linetype_name, "Continuous")) {
                rec.ltype_flags = 2;
                rec.target_handle = 0;
            } else {
                std::uint64_t lt = 0;
                const auto& ltypes = ctx.ltype_by_name != nullptr ? *ctx.ltype_by_name : kEmptyTable;
                if (!LookupNameCI(ltypes, op.linetype_name, &lt)) {
                    reject("线型名「" + op.linetype_name + "」不在本图 LTYPE 表");
                    continue;
                }
                rec.ltype_flags = 3;
                rec.target_handle = lt;
            }
        } else if (op.kind == EditOp::Kind::kSetDimStyle) {
            if (e.Type() != core::EntityType::kDimension) {
                reject("setDimStyle 只作用于 DIMENSION 七型（实为 " +
                       std::string(e.TypeName()) + "）");
                continue;
            }
            std::uint64_t st = 0;
            const auto& table =
                ctx.dimstyle_by_name != nullptr ? *ctx.dimstyle_by_name : kEmptyTable;
            if (!LookupNameCI(table, op.style_name, &st)) {
                reject("标注样式「" + op.style_name + "」不在本图 DIMSTYLE 表");
                continue;
            }
            rec.field = EntityAttrPlanOp::Field::kDimStyle;
            rec.target_handle = st;
        } else if (op.kind == EditOp::Kind::kSetTextStyle) {
            const auto t = e.Type();
            if (t != core::EntityType::kText && t != core::EntityType::kMText &&
                t != core::EntityType::kAttrib && t != core::EntityType::kAttDef) {
                reject("setTextStyle 只作用于 TEXT/MTEXT/ATTRIB/ATTDEF（实为 " +
                       std::string(e.TypeName()) + "）");
                continue;
            }
            std::uint64_t st = 0;
            const auto& table = ctx.style_by_name != nullptr ? *ctx.style_by_name : kEmptyTable;
            if (!LookupNameCI(table, op.style_name, &st)) {
                reject("文字样式「" + op.style_name + "」不在本图 STYLE 表");
                continue;
            }
            rec.field = EntityAttrPlanOp::Field::kTextStyle;
            rec.target_handle = st;
        } else {
            if (e.Type() != core::EntityType::kTable) {
                reject("setTableStyle 只作用于 ACAD_TABLE（实为 " +
                       std::string(e.TypeName()) + "）");
                continue;
            }
            std::uint64_t st = 0;
            const auto& table =
                ctx.tablestyle_by_name != nullptr ? *ctx.tablestyle_by_name : kEmptyTable;
            if (!LookupNameCI(table, op.style_name, &st)) {
                reject("表格样式「" + op.style_name + "」不在本图 TABLESTYLE 表");
                continue;
            }
            rec.field = EntityAttrPlanOp::Field::kTableStyle;
            rec.target_handle = st;
        }
        (*plan)[h].push_back(rec);
        (*plan_indices)[h].push_back(i);
        o.handle = h;
    }
}

}
