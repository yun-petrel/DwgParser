#include "edit_ops_table_plans.hpp"

namespace dwg::api {
namespace edit_ops_detail {

std::string PlanTableKnifeFamilies(const TableKnifePlanContext& ctx,
                                   TableKnifePlans* out) {

    std::set<std::uint64_t> layer_handles;
    for (const auto& [h, ed] : *ctx.layer_edits) layer_handles.insert(h);
    for (const auto& [h, ed] : *ctx.layer_flag_edits) layer_handles.insert(h);
    std::set<std::uint64_t> value_handles;
    for (const auto& [h, idx] : *ctx.value_index) value_handles.insert(h);

    if (ctx.has_table_clone) {
        const std::string tc_why = PlanTableClones(
            *ctx.host_doc, *ctx.objects, *ctx.frames, ctx.version, *ctx.ops, value_handles,
            *ctx.pending_delete, layer_handles, ctx.transplant->faces, ctx.outcomes,
            &out->clone_host_frames, &out->clone_aux_handles, ctx.added, ctx.control_patches,
            ctx.used_new_handles, ctx.max_handle, &out->clone_plans);
        if (!tc_why.empty()) return tc_why;
    }

    std::set<std::uint64_t> already;
    for (const auto& f : ctx.transplant->faces) already.insert(f.dst);
    for (const auto& p : out->clone_plans)
        for (const auto& f : p.faces) already.insert(f.donor);

    if (ctx.has_table_shrink) {
        const std::string ts_why = PlanTableRowShrinks(
            *ctx.host_doc, *ctx.objects, *ctx.frames, ctx.version, *ctx.ops, value_handles,
            *ctx.pending_delete, layer_handles, already, ctx.outcomes, &out->shrink_frames,
            &out->shrink_records);
        if (!ts_why.empty()) return ts_why;
    }
    for (const auto& kv : out->shrink_frames) already.insert(kv.first);

    if (ctx.has_table_row_remove) {
        const std::string tr_why = PlanTableRowRemoves(
            *ctx.host_doc, *ctx.objects, *ctx.frames, ctx.version, *ctx.ops, value_handles,
            *ctx.pending_delete, layer_handles, already, ctx.outcomes, &out->remove_frames,
            &out->remove_records);
        if (!tr_why.empty()) return tr_why;
    }
    for (const auto& kv : out->remove_frames) already.insert(kv.first);

    if (ctx.has_table_row_insert) {
        const std::string ti_why = PlanTableRowInserts(
            *ctx.host_doc, *ctx.objects, *ctx.frames, ctx.version, *ctx.ops, value_handles,
            *ctx.pending_delete, layer_handles, already, ctx.outcomes, &out->insert_frames,
            &out->insert_records);
        if (!ti_why.empty()) return ti_why;
    }
    for (const auto& kv : out->insert_frames) already.insert(kv.first);

    if (ctx.has_table_col_insert) {
        const std::string tc_why = PlanTableColumnInserts(
            *ctx.host_doc, *ctx.objects, *ctx.frames, ctx.version, *ctx.ops, value_handles,
            *ctx.pending_delete, layer_handles, already, ctx.outcomes,
            &out->col_insert_frames, &out->col_insert_records);
        if (!tc_why.empty()) return tc_why;
    }

    return {};
}

}
}
