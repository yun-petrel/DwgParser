#include "edit_ops_layers_internal.hpp"

#include <algorithm>
#include <cctype>
#include <string>

namespace dwg::api {
namespace edit_ops_detail {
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

}

void PlanLayerEdits(const LayerPlanContext& ctx, EditOpsResult* result, LayerEditPlan* plan) {
    const auto& ops = *ctx.ops;
    const auto& frame_by_handle = *ctx.frame_by_handle;
    const auto& pending_delete = *ctx.pending_delete;
    const auto& value_op_indices = *ctx.value_op_indices;
    const auto& transform_handles = *ctx.transform_handles;
    const auto& layer_by_name = *ctx.layer_by_name;
    const auto& layer_record_handles = *ctx.layer_record_handles;
    for (std::size_t i = 0; i < ops.size(); ++i) {
        const auto kind = ops[i].kind;
        const bool is_layer_slot = kind == EditOp::Kind::kSetLayer;
        const bool is_record_op = kind == EditOp::Kind::kSetLayerFlags ||
                                  kind == EditOp::Kind::kSetLayerColor ||
                                  kind == EditOp::Kind::kSetLayerLinetype;
        if (!is_layer_slot && !is_record_op) continue;
        const auto& op = ops[i];
        auto& o = result->outcomes[i];
        const auto reject = [&](std::string reason) {
            o.status = OpOutcome::Status::kRejected;
            o.applied = false;
            o.reason = std::move(reason);
        };
        const auto conflict = [&](std::uint64_t handle) {
            return value_op_indices.count(handle) != 0 || pending_delete.count(handle) != 0 ||
                   transform_handles.count(handle) != 0;
        };
        if (is_layer_slot) {
            if (frame_by_handle.find(op.target) == frame_by_handle.end()) {
                reject("句柄不在本图对象流");
                continue;
            }
            if (op.layer_name.empty()) {
                reject("setLayer 缺 layer（目标图层名）");
                continue;
            }
            const auto lit = layer_by_name.find(op.layer_name);
            if (lit == layer_by_name.end()) {
                reject("图层名「" + op.layer_name + "」不在本图 LAYER 表");
                continue;
            }
            if (conflict(op.target)) {
                reject("setLayer 与同柄值级/变换/删除刀逐帧互斥（须分单）");
                continue;
            }
            if (plan->layer_edits.count(op.target) != 0) {
                reject("同柄两枚 setLayer（逐帧互斥，须分单）");
                continue;
            }
            plan->layer_edits.emplace(op.target, lit->second);
            plan->layer_op_indices[op.target].push_back(i);
            continue;
        }
        const char* opname = kind == EditOp::Kind::kSetLayerFlags    ? "setLayerFlags"
                             : kind == EditOp::Kind::kSetLayerColor  ? "setLayerColor"
                                                                     : "setLayerLinetype";

        std::uint64_t handle = op.target;
        if (handle == 0) {
            if (op.layer_name.empty()) {
                reject(std::string(opname) + " 缺 handle 或 layer（二选一）");
                continue;
            }
            if (!LookupNameCI(layer_by_name, op.layer_name, &handle)) {
                reject("图层名「" + op.layer_name + "」不在本图 LAYER 表");
                continue;
            }
        }
        if (layer_record_handles.count(handle) == 0) {
            reject(std::string(opname) + " 的靶不是本图 LAYER 表记录");
            continue;
        }
        if (conflict(handle)) {
            reject(std::string(opname) + " 与同柄值级/变换/删除刀逐帧互斥（须分单）");
            continue;
        }
        LayerRecordOp rec;
        if (kind == EditOp::Kind::kSetLayerFlags) {
            rec.field = LayerRecordOp::Field::kFlags;
            rec.has_locked = op.has_locked;
            rec.locked = op.locked;
            rec.has_on = op.has_on;
            rec.on = op.on;
            rec.has_frozen = op.has_frozen;
            rec.frozen = op.frozen;
            if (!rec.has_locked && !rec.has_on && !rec.has_frozen) {
                reject("setLayerFlags 至少给 on/frozen/locked 之一");
                continue;
            }
        } else if (kind == EditOp::Kind::kSetLayerColor) {
            rec.field = LayerRecordOp::Field::kColor;
            rec.color = op.attr_color;
            if (rec.color < 1 || rec.color > 255) {
                reject("setLayerColor 的 color 须为 1..255 的整数（ACI）");
                continue;
            }
        } else {
            rec.field = LayerRecordOp::Field::kLinetype;
            if (AsciiIEqual(op.linetype_name, "ByLayer") ||
                AsciiIEqual(op.linetype_name, "ByBlock")) {
                reject("setLayerLinetype：图层的默认线型不能设为 ByLayer/ByBlock"
                       "（与 Database::SetLayerLinetype 同口径）");
                continue;
            }
            std::uint64_t lt_handle = 0;
            const bool found =
                ctx.ltype_by_name != nullptr &&
                LookupNameCI(*ctx.ltype_by_name, op.linetype_name, &lt_handle);
            if (!found) {
                reject("setLayerLinetype：本图未加载线型「" + op.linetype_name + "」");
                continue;
            }
            rec.ltype_handle = lt_handle;
        }
        plan->layer_record_ops[handle].push_back(rec);
        plan->layer_record_op_indices[handle].push_back(i);
        o.handle = handle;
    }
}

}
}
