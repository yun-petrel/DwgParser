#include <algorithm>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "edit_ops_apply_internal.hpp"
#include "edit_ops_layout.hpp"
#include "dwg/core/document.hpp"
#include "dwg/core/format/container_r2000.hpp"
#include "dwg/core/model/entities/symbol_tables.hpp"
#include "dwg/core/objects/layout_ops.hpp"
#include "dwg/core/objects/object_frame.hpp"
#include "dwg/core/objects/object_walker.hpp"

namespace dwg::api {
namespace {

std::string Hex64(std::uint64_t v) {
    static const char* kD = "0123456789ABCDEF";
    std::string s;
    do {
        s.insert(s.begin(), kD[v & 0xF]);
        v >>= 4;
    } while (v != 0);
    return s;
}

std::span<const std::uint8_t> FrameSpan(std::span<const std::uint8_t> objects,
                                        const core::objects::ObjectFrame& f) {
    return std::span<const std::uint8_t>(objects.data() + f.MsStart(),
                                         static_cast<std::size_t>(f.BodyEnd()) + 2 -
                                             f.MsStart());
}

}

std::string PlanViewFits(
    const core::Document& fit_doc, std::span<const std::uint8_t> objects,
    const std::vector<core::objects::ObjectFrame>& frames, const std::vector<EditOp>& ops,
    std::vector<OpOutcome>* outcomes, std::map<std::uint64_t, std::vector<std::uint8_t>>* fit_frames,
    std::map<std::size_t, core::objects::ViewFitPlan>* plans) {
    std::map<std::uint64_t, const core::objects::ObjectFrame*> frame_of;
    for (const auto& f : frames) frame_of[f.Handle()] = &f;
    for (std::size_t i = 0; i < ops.size(); ++i) {
        if (ops[i].kind != EditOp::Kind::kFitView) continue;
        const auto reject = [&](std::string reason) {
            auto& o = (*outcomes)[i];
            o.status = OpOutcome::Status::kRejected;
            o.applied = false;
            o.handle = 0;
            o.reason = std::move(reason);
        };
        core::objects::ViewFitPlan plan;
        std::string why;
        if (!core::objects::PlanViewFit(fit_doc, ops[i].margin, &plan, &why)) {
            reject(why);
            continue;
        }
        const auto fit = frame_of.find(plan.vport_handle);
        if (fit == frame_of.end()) {
            reject("活动视口句柄 0x" + Hex64(plan.vport_handle) + " 不在本图对象流");
            continue;
        }
        std::vector<std::uint8_t> bytes;
        if (!core::objects::BuildFittedVportFrame(
                FrameSpan(objects, *fit->second),
                static_cast<std::int64_t>(fit->second->MsStart()) * 8, plan, &bytes, &why)) {
            reject(why);
            continue;
        }
        (*outcomes)[i].handle = plan.vport_handle;
        plans->emplace(i, plan);
        (*fit_frames)[plan.vport_handle] = std::move(bytes);
    }
    return {};
}

std::string ApplyViewFitPassR2000(const std::string& source_name,
                                  const std::vector<std::uint8_t>& source,
                                  const std::vector<EditOp>& ops,
                                  std::vector<OpOutcome>* outcomes,
                                  std::vector<std::uint8_t>* final_bytes) {
    if (source.size() < 6) return "fitView R2000：源文件读不进";
    core::Diagnostics diags;
    auto container = core::format::ContainerR2000::TryParse(source, diags);
    if (!container) return "fitView R2000：容器解析失败\n" + diags.ToText();
    auto walk = core::objects::WalkObjects(source, container->ObjectMap(),
                                           core::DwgVersion::kAc1015, diags);
    if (walk.frames.empty()) return "fitView R2000：对象流无可定位帧";
    std::vector<core::objects::ObjectFrame> frames = std::move(walk.frames);

    core::Document fit_doc = core::Document::LoadFromBytes(source_name, source);
    std::map<std::uint64_t, std::vector<std::uint8_t>> fit_frames;
    std::map<std::size_t, core::objects::ViewFitPlan> plans;
    const std::string plan_why =
        PlanViewFits(fit_doc, source, frames, ops, outcomes, &fit_frames, &plans);
    if (!plan_why.empty()) return plan_why;
    for (const auto& o : *outcomes) {
        if (o.status == OpOutcome::Status::kRejected &&
            ops[o.index].kind == EditOp::Kind::kFitView) {
            return "fitView 预判失败（第 " + std::to_string(o.index + 1) + " 枚：" + o.reason +
                   "）⇒ 相机不改、整单退回";
        }
    }
    if (fit_frames.empty()) return "fitView R2000：没有可落地的取景登记";

    std::vector<std::uint8_t> product = source;
    for (const auto& [handle, bytes] : fit_frames) {
        bool found = false;
        for (const auto& f : frames) {
            if (f.Handle() != handle) continue;
            const std::size_t start = f.MsStart();
            const std::size_t end = static_cast<std::size_t>(f.BodyEnd()) + 2;
            if (end > product.size() || end - start != bytes.size()) {
                return "fitView R2000：帧长自证不合（同长刀被推翻）";
            }
            std::copy(bytes.begin(), bytes.end(),
                      product.begin() + static_cast<std::ptrdiff_t>(start));
            found = true;
            break;
        }
        if (!found) {
            return "fitView R2000：取景句柄 0x" + Hex64(handle) + " 不在对象映射";
        }
    }

    core::Document verified = core::Document::LoadFromBytes(source_name, product);
    for (const auto& [index, plan] : plans) {
        const core::VportRecordObject* vport = nullptr;
        for (const auto& t : verified.TableObjects()) {
            const auto* v = dynamic_cast<const core::VportRecordObject*>(t.get());
            if (v != nullptr && v->HandleId() == plan.vport_handle) vport = v;
        }
        if (vport == nullptr) {
            return "自证不合：产物回读里 VPORT h=0x" + Hex64(plan.vport_handle) + " 缺席";
        }
        if (vport->ViewSize() != plan.view_size || vport->ViewWidth() != plan.view_width ||
            vport->ViewCenterX() != plan.center_x || vport->ViewCenterY() != plan.center_y) {
            return "自证不合：产物回读 h=0x" + Hex64(plan.vport_handle) + " 相机值未落盘";
        }
        (void)index;
    }
    *final_bytes = std::move(product);
    return {};
}

bool ApplyR2000ViewFitIfNeeded(const std::string& source_path,
                               const std::string& out_path,
                               const std::vector<std::uint8_t>& source,
                               const std::vector<EditOp>& ops, EditOpsResult* result,
                               std::string* failure) {
    bool has_view_fit = false;
    for (const auto& op : ops) {
        if (op.kind == EditOp::Kind::kFitView) has_view_fit = true;
    }
    if (!has_view_fit) return false;
    std::vector<std::uint8_t> fitted;
    const std::string fit_why =
        ApplyViewFitPassR2000(source_path, source, ops, &result->outcomes, &fitted);
    if (!fit_why.empty()) {
        if (failure != nullptr) *failure = fit_why;
        return true;
    }
    if (!WriteWhole(out_path, fitted)) {
        if (failure != nullptr) *failure = "写不进产物: " + out_path;
        return true;
    }
    result->written = true;
    for (auto& o : result->outcomes) {
        o.status = OpOutcome::Status::kApplied;
        o.applied = true;
        o.verified = true;
    }
    result->detail = "操作单：fitView R2000 相机同长改写（" +
                     std::to_string(source.size()) + " → " +
                     std::to_string(fitted.size()) + " 字节）";
    return true;
}

bool ApplyR2000FitLayerMix(const std::string& source_path, const std::string& out_path,
                           const std::vector<std::uint8_t>& source,
                           const std::vector<EditOp>& ops, EditOpsResult& result,
                           std::string* failure) {
    std::vector<std::uint8_t> fitted;
    const std::string fit_why =
        ApplyViewFitPassR2000(source_path, source, ops, &result.outcomes, &fitted);
    if (!fit_why.empty()) {
        if (failure != nullptr) *failure = fit_why;
        return true;
    }
    std::string layer_why;
    auto layered = RunR2000LayerOps(source_path, fitted, ops, result, &layer_why);
    if (!layered) {
        if (failure != nullptr) *failure = layer_why;
        return true;
    }
    if (!WriteWhole(out_path, *layered)) {
        if (failure != nullptr) *failure = "写不进产物: " + out_path;
        return true;
    }
    result.written = true;
    for (auto& o : result.outcomes) {
        if (o.status == OpOutcome::Status::kApplied) o.verified = true;
    }
    result.detail = "操作单（R2000）：fitView + 层刀同单（" +
                    std::to_string(source.size()) + " → " +
                    std::to_string(layered->size()) + " 字节）";
    return true;
}

bool ApplyR2000FitValueMix(const std::string& source_path, const std::string& out_path,
                           const std::vector<std::uint8_t>& source,
                           const std::vector<EditOp>& ops, core::DwgVersion version,
                           EditOpsResult& result, std::string* failure) {
    std::vector<std::uint8_t> fitted;
    const std::string fit_why =
        ApplyViewFitPassR2000(source_path, source, ops, &result.outcomes, &fitted);
    if (!fit_why.empty()) {
        if (failure != nullptr) *failure = fit_why;
        return true;
    }
    core::objects::GeometryEditMap edit_map;
    std::map<std::uint64_t, std::vector<std::size_t>> value_op_indices;
    std::set<std::uint64_t> transform_handles;
    std::map<std::uint64_t, double> dimstyle_scale;
    const std::string register_why = RegisterValueOps(ops, &result.outcomes, version,
                                                      &edit_map, &value_op_indices,
                                                      &transform_handles,
                                                      &dimstyle_scale);
    if (!register_why.empty()) {
        if (failure != nullptr) *failure = register_why;
        return true;
    }
    std::string value_why;
    auto patched = RunR2000ValueOpsBytes(source_path, fitted, ops, version, edit_map,
                                         value_op_indices, result, &value_why);
    if (!patched) {
        if (failure != nullptr) *failure = value_why;
        return true;
    }
    if (!WriteWhole(out_path, *patched)) {
        if (failure != nullptr) *failure = "写不进产物: " + out_path;
        return true;
    }
    result.written = true;
    for (auto& o : result.outcomes) {
        if (o.status == OpOutcome::Status::kApplied) o.verified = true;
    }
    result.detail = "操作单（R2000）：fitView + 值级编辑 " +
                    std::to_string(value_op_indices.size()) + " 柄（" +
                    std::to_string(source.size()) + " → " +
                    std::to_string(patched->size()) + " 字节）";
    return true;
}

}
