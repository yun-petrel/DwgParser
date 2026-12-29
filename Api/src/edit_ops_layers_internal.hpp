#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "dwg/api/edit_ops_apply.hpp"

namespace dwg::api {
namespace edit_ops_detail {

struct LayerRecordOp {
    enum class Field : std::uint8_t { kFlags, kColor, kLinetype };
    Field field = Field::kFlags;
    bool has_locked = false;
    bool locked = false;
    bool has_on = false;
    bool on = true;
    bool has_frozen = false;
    bool frozen = false;
    int color = 0;
    std::uint64_t ltype_handle = 0;
};

struct LayerEditPlan {
    std::map<std::uint64_t, std::uint64_t> layer_edits;
    std::map<std::uint64_t, std::vector<std::size_t>> layer_op_indices;

    std::map<std::uint64_t, std::vector<LayerRecordOp>> layer_record_ops;
    std::map<std::uint64_t, std::vector<std::size_t>> layer_record_op_indices;

    std::map<std::uint64_t, bool> layer_flag_edits;
    std::map<std::uint64_t, std::vector<std::size_t>> layer_flag_op_indices;
};

struct LayerPlanContext {
    const std::vector<EditOp>* ops = nullptr;
    const std::map<std::uint64_t, std::size_t>* frame_by_handle = nullptr;
    const std::set<std::uint64_t>* pending_delete = nullptr;
    const std::map<std::uint64_t, std::vector<std::size_t>>* value_op_indices = nullptr;
    const std::set<std::uint64_t>* transform_handles = nullptr;
    const std::map<std::string, std::uint64_t>* layer_by_name = nullptr;
    const std::set<std::uint64_t>* layer_record_handles = nullptr;

    const std::map<std::string, std::uint64_t>* ltype_by_name = nullptr;
};

void PlanLayerEdits(const LayerPlanContext& ctx, EditOpsResult* result, LayerEditPlan* plan);

}
}
